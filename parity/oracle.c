// The GEOS side of the parity tests. Only this program links GEOS.
//
//   oracle gen SEED START COUNT [nonfinite] [dense]   seeded random pairs -> cases
//   oracle read < cases.txt                   name TAB A TAB B, as WKT or hex WKB  -> cases, names on stderr
//   oracle run < cases                        ask GEOS                   -> results
//   oracle one K < case                       only result K of one case  -> one 32-bit word
//   oracle wkt < cases                        cases as text
//   oracle bench OP [prepared | threads N] < cases   nanoseconds for a call; see bench/bench.py
//   oracle compare GEOS.out OTHER.out         counts, then one line for each mismatch
//   oracle compare-valid OURS < cases         GEOSisValid against `cli valid`: a line for each mismatch, then counts
//   oracle compare-repair OURS < cases        GEOSMakeValid (linework) against `cli repair`, after both are normalized
//   oracle repair < cases                     GEOSMakeValid in the format of `cli repair`, for server/test_server.py
//   oracle bench-repair < cases                times GEOSMakeValid on the invalid, finite and moderate geometries
//
// A case is a run of 64-bit little-endian words: the number of words that follow, then A, then B.
// A geometry is its type number and a count, then its members, or its rings if it is a point,
// a line or a polygon. A ring is a count and then the bits of x and y for each vertex.
// So no coordinate is ever written as text, and NaN and EMPTY stay apart.
//
// A result is NRESULTS 32-bit words for each case: each call on (A,B), then each on (B,A).
// Every case's results are written at once, so after a crash the output says which case did it.

#include <geos_c.h>
#include <math.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define PINNED "3.15.1-"

enum { POINT, LINE, LINEARRING, POLYGON, MULTIPOINT, MULTILINE, MULTIPOLYGON, COLLECTION };
enum { INTERSECTS, DISJOINT, EQUALS, TOUCHES, CROSSES, WITHIN, CONTAINS, OVERLAPS, COVERS, COVEREDBY, RELATE, PATTERN };
enum { R_ERROR = 2, R_UNSUPPORTED = 3, R_CRASH = 4, R_HANG = 5, R_MATRIX = 16 };

static const char *const PATTERNS[] = {
    "T*F**F***", "FF*FF****", "T********", "0********", "212101212", "T*T***T**", "F***T****",
    // a short pattern, a bad symbol, and lower-case symbols
    "T*F", "T*F**F**X", "t*f**f***"};
static const char *const NAMES[] = {"intersects", "disjoint", "equals", "touches", "crosses", "within",
                                    "contains", "overlaps", "covers", "coveredBy", "relate"};
#define NPATTERNS 10
#define NOPS (PATTERN + NPATTERNS)
#define NRESULTS (2 * NOPS)

static _Thread_local GEOSContextHandle_t ctx;

static void fail(const char *why) {
    fprintf(stderr, "oracle: %s\n", why);
    exit(3);
}

// ---- Words

typedef struct {
    uint64_t *at;
    size_t n, cap;
} Words;

static void push(Words *w, uint64_t v) {
    if (w->n == w->cap) {
        w->cap = w->cap ? 2 * w->cap : 256;
        w->at = realloc(w->at, w->cap * sizeof *w->at);
        if (!w->at) fail("out of memory");
    }
    w->at[w->n++] = v;
}

static void push_f64(Words *w, double v) {
    uint64_t bits = 0x7FF8000000000000u;  // every NaN, since processors disagree about its sign
    if (v == v) memcpy(&bits, &v, 8);
    push(w, bits);
}

static double f64(uint64_t bits) {
    double v;
    memcpy(&v, &bits, 8);
    return v;
}

static void write_case(Words *w) {
    uint64_t n = w->n;
    if (fwrite(&n, 8, 1, stdout) != 1 || fwrite(w->at, 8, n, stdout) != n) fail("cannot write a case");
}

static bool read_case(Words *w) {
    uint64_t n;
    size_t got = fread(&n, 1, 8, stdin);
    if (got == 0) return false;
    if (got != 8 || n > (1u << 28)) fail("bad case header");
    w->n = 0;
    while (w->cap < n) push(w, 0);
    w->n = n;
    if (fread(w->at, 8, n, stdin) != n) fail("a case is cut short");
    return true;
}

typedef struct {
    const uint64_t *at, *end;
} Cursor;

static uint64_t next(Cursor *c) {
    if (c->at == c->end) fail("a case ends too early");
    return *c->at++;
}

// ---- Between words and GEOS

static GEOSCoordSequence *seq_from(Cursor *c) {
    uint64_t n = next(c);
    if (n > (uint64_t)(c->end - c->at) / 2) fail("a ring is cut short");
    GEOSCoordSequence *cs = GEOSCoordSeq_create_r(ctx, (unsigned)n, 2);
    for (uint64_t i = 0; i < n; i++) {
        double x = f64(next(c)), y = f64(next(c));
        GEOSCoordSeq_setXY_r(ctx, cs, (unsigned)i, x, y);
    }
    return cs;
}

/// NULL if GEOS doesn't accept the geometry. It always reads the whole geometry.
static GEOSGeometry *geos_from(Cursor *c) {
    uint64_t kind = next(c), n = next(c);
    if (kind > COLLECTION || n > (uint64_t)(c->end - c->at)) fail("bad geometry header");
    if (kind <= LINEARRING) {
        if (n != 1) fail("a point or a line has one run of coordinates");
        GEOSCoordSequence *cs = seq_from(c);
        return kind == POINT  ? GEOSGeom_createPoint_r(ctx, cs)
               : kind == LINE ? GEOSGeom_createLineString_r(ctx, cs)
                              : GEOSGeom_createLinearRing_r(ctx, cs);
    }
    GEOSGeometry **parts = calloc(n + 1, sizeof *parts);
    unsigned made = 0;
    for (uint64_t i = 0; i < n; i++) {
        GEOSGeometry *part = kind == POLYGON ? GEOSGeom_createLinearRing_r(ctx, seq_from(c)) : geos_from(c);
        if (part) parts[made++] = part;
    }
    GEOSGeometry *out = NULL;
    if (made == n) {
        if (kind != POLYGON) out = GEOSGeom_createCollection_r(ctx, (int)kind, parts, made);
        else if (n == 0) fail("a polygon has a shell, even if it is empty");
        else out = GEOSGeom_createPolygon_r(ctx, parts[0], parts + 1, made - 1);
    } else {
        for (unsigned i = 0; i < made; i++) GEOSGeom_destroy_r(ctx, parts[i]);
    }
    free(parts);
    return out;
}

static void ring_to(Words *w, const GEOSGeometry *g) {
    const GEOSCoordSequence *cs = GEOSGeom_getCoordSeq_r(ctx, g);
    unsigned n = 0;
    GEOSCoordSeq_getSize_r(ctx, cs, &n);
    push(w, n);
    for (unsigned i = 0; i < n; i++) {
        double x, y;
        GEOSCoordSeq_getXY_r(ctx, cs, i, &x, &y);
        push_f64(w, x);
        push_f64(w, y);
    }
}

/// False if it has a type that is out of scope, such as a curve.
static bool geos_to(Words *w, const GEOSGeometry *g) {
    int kind = GEOSGeomTypeId_r(ctx, g);
    if (kind < 0 || kind > COLLECTION) return false;
    push(w, (uint64_t)kind);
    if (kind <= LINEARRING) {
        push(w, 1);
        ring_to(w, g);
    } else if (kind == POLYGON) {
        int holes = GEOSGetNumInteriorRings_r(ctx, g);
        push(w, (uint64_t)holes + 1);
        ring_to(w, GEOSGetExteriorRing_r(ctx, g));
        for (int i = 0; i < holes; i++) ring_to(w, GEOSGetInteriorRingN_r(ctx, g, i));
    } else {
        int n = GEOSGetNumGeometries_r(ctx, g);
        push(w, (uint64_t)n);
        for (int i = 0; i < n; i++)
            if (!geos_to(w, GEOSGetGeometryN_r(ctx, g, i))) return false;
    }
    return true;
}

// ---- gen: random pairs. A case depends only on the seed and its number.
//
// Vertices come from a small lattice, so contacts, shared edges and collinear overlaps are common.
// A map for each case then moves the lattice to coordinates that round badly.

typedef struct {
    uint64_t s;
    int map, size;
    bool nonfinite;
    int pieces;   // of each edge; 0 if not dense
    size_t ring;  // where the vertices of the ring start in `out`
    const double *other;  // x and y of each vertex of the pair's first geometry
    size_t nother;
    double *seen;
    size_t nseen, cseen;
    Words *out;
} Gen;

static uint64_t rnd(Gen *g) {  // splitmix64
    g->s += 0x9E3779B97F4A7C15u;
    uint64_t z = g->s;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9u;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBu;
    return z ^ (z >> 31);
}

static int pick(Gen *g, int n) { return (int)(rnd(g) % (uint64_t)n); }

static double nudge(Gen *g, double v) {
    int n = pick(g, 9) - 4;
    for (; n > 0; n--) v = nextafter(v, INFINITY);
    for (; n < 0; n++) v = nextafter(v, -INFINITY);
    return v;
}

static void lattice(Gen *g, int i, int j, double *x, double *y) {
    double a = i, b = j;
    switch (g->map) {
    case 0: case 1: case 2: *x = a; *y = b; break;
    case 3: *x = a * 0.1 + 0.1; *y = b * 0.7 - 0.3; break;
    case 4: *x = 500000.1 + a * 0.37; *y = 4649776.22 + b * 0.11; break;
    case 5: *x = a * 0.9 + b * 0.4358; *y = b * 0.9 - a * 0.4358; break;
    case 6: *x = a / 3.0 + b / 7.0; *y = b / 3.0 + a / 11.0; break;
    case 7: *x = a * 1e155; *y = b * 1e155; break;
    case 8: *x = a * 1e-170; *y = b * 1e-170; break;
    default: *x = a / 3.0; *y = b / 3.0;
    }
    if (g->map >= 9 && pick(g, 4) == 0) {
        *x = nudge(g, *x);
        *y = nudge(g, *y);
    }
    if (g->nonfinite && pick(g, 12) == 0) {
        double bad = pick(g, 2) ? NAN : pick(g, 2) ? INFINITY : -INFINITY;
        *(pick(g, 2) ? x : y) = bad;
    }
}

static void vertex(Gen *g, double *x, double *y) {
    if (g->nother > 1 && pick(g, 5) == 0) {
        // A vertex of the other geometry, or a rounded point on one of its edges.
        const double *p = g->other + 2 * (size_t)pick(g, (int)g->nother - 1);
        double t = pick(g, 5) / 4.0;
        *x = p[0] + (p[2] - p[0]) * t;
        *y = p[1] + (p[3] - p[1]) * t;
        return;
    }
    int i = pick(g, g->size), j = pick(g, g->size);
    lattice(g, i, j, x, y);
}

static void put_one(Gen *g, double x, double y) {
    push_f64(g->out, x);
    push_f64(g->out, y);
    if (g->nseen == g->cseen) {
        g->cseen = g->cseen ? 2 * g->cseen : 64;
        g->seen = realloc(g->seen, g->cseen * 2 * sizeof *g->seen);
        if (!g->seen) fail("out of memory");
    }
    g->seen[2 * g->nseen] = x;
    g->seen[2 * g->nseen++ + 1] = y;
}

static void put(Gen *g, double x, double y) {
    if (g->out->n > g->ring) {
        double px = f64(g->out->at[g->out->n - 2]), py = f64(g->out->at[g->out->n - 1]);
        for (int k = 1; k < g->pieces; k++) put_one(g, px + (x - px) * k / g->pieces, py + (y - py) * k / g->pieces);
    }
    put_one(g, x, y);
}

static size_t open_ring(Gen *g) {
    push(g->out, 0);
    return g->ring = g->out->n;
}

static void end_ring(Gen *g, size_t start, bool close) {
    if (close) put(g, f64(g->out->at[start]), f64(g->out->at[start + 1]));
    g->out->at[start - 1] = (g->out->n - start) / 2;
}

static void random_run(Gen *g, bool close) {
    size_t start = open_ring(g);
    for (int n = 2 + pick(g, g->pieces ? 60 : 5); n > 0; n--) {
        double x, y;
        vertex(g, &x, &y);
        put(g, x, y);
        if (pick(g, 12) == 0) put(g, x, y);
    }
    end_ring(g, start, close);
}

// A star around (ci, cj) with one vertex for each compass direction, so it is a valid ring.
static void star(Gen *g, int ci, int cj, const int *radius, bool ccw) {
    static const int dx[] = {1, 1, 0, -1, -1, -1, 0, 1}, dy[] = {0, 1, 1, 1, 0, -1, -1, -1};
    size_t start = open_ring(g);
    for (int k = 0; k < 8; k++) {
        int d = ccw ? k : 7 - k;
        double x, y;
        if (!radius[d]) continue;
        lattice(g, ci + dx[d] * radius[d], cj + dy[d] * radius[d], &x, &y);
        put(g, x, y);
    }
    end_ring(g, start, true);
}

static void gen_polygon(Gen *g) {
    int shape = pick(g, 8);
    if (shape < 4) {
        int ci = pick(g, g->size), cj = pick(g, g->size), shell[8], hole[8];
        for (int d = 0; d < 8; d++) {
            // The diagonals keep the star valid, so a direction on an axis can be dropped.
            shell[d] = 2 + pick(g, 3);
            if (d % 2 == 0 && pick(g, 3) == 0) shell[d] = 0;
            hole[d] = d % 2;
        }
        push(g->out, shape == 0 ? 2 : 1);
        star(g, ci, cj, shell, pick(g, 2));
        if (shape == 0) star(g, ci, cj, hole, pick(g, 2));
    } else if (shape < 6) {
        int i = pick(g, g->size), j = pick(g, g->size), w = 1 + pick(g, g->size), h = 1 + pick(g, g->size);
        const int ii[] = {i, i + w, i + w, i}, jj[] = {j, j, j + h, j + h};
        push(g->out, 1);
        size_t start = open_ring(g);
        for (int k = 0; k < 4; k++) {
            double x, y;
            lattice(g, ii[k], jj[k], &x, &y);
            put(g, x, y);
        }
        end_ring(g, start, true);
    } else {
        // Often invalid, and the second ring is often outside the first.
        int n = 1 + pick(g, 2);
        push(g->out, (uint64_t)n);
        while (n--) random_run(g, true);
    }
}

static void gen_geometry(Gen *g, int kind, int depth) {
    bool empty = pick(g, 14) == 0;
    push(g->out, (uint64_t)kind);
    if (kind <= POLYGON && empty) {
        push(g->out, 1);
        push(g->out, 0);
    } else if (kind == POINT) {
        double x, y;
        push(g->out, 1);
        push(g->out, 1);
        vertex(g, &x, &y);
        put_one(g, x, y);
    } else if (kind == LINE) {
        push(g->out, 1);
        bool close = pick(g, 5) == 0;
        random_run(g, close);
    } else if (kind == POLYGON) {
        gen_polygon(g);
    } else {
        int n = empty ? 0 : 1 + pick(g, 3);
        push(g->out, (uint64_t)n);
        while (n--) {
            static const int any[] = {POINT, LINE, POLYGON, MULTIPOINT, MULTILINE, MULTIPOLYGON, COLLECTION};
            int member = kind == MULTIPOINT     ? POINT
                         : kind == MULTILINE    ? LINE
                         : kind == MULTIPOLYGON ? POLYGON
                                                : any[pick(g, depth < 2 ? 7 : 3)];
            gen_geometry(g, member, depth + 1);
        }
    }
}

static void gen(uint64_t seed, uint64_t start, uint64_t count, bool nonfinite, bool dense) {
    static const int tops[] = {POINT, LINE, LINE, POLYGON, POLYGON, MULTIPOINT, MULTILINE, MULTIPOLYGON, MULTIPOLYGON, COLLECTION};
    Words w = {0};
    double *a = NULL, *b = NULL;
    size_t ca = 0, cb = 0;
    for (uint64_t i = start; i < start + count; i++) {
        Gen g = {.s = seed * 0xD1342543DE82EF95u + i * 0x2545F4914F6CDD1Du, .nonfinite = nonfinite, .out = &w, .seen = a, .cseen = ca};
        w.n = 0;
        g.map = pick(&g, 12);
        g.size = 3 + pick(&g, 6);
        if (dense) {
            g.pieces = 1 + pick(&g, 12);
            g.size *= 1 + pick(&g, 4);
        }
        int kind = tops[pick(&g, 10)];
        gen_geometry(&g, kind, 0);
        a = g.seen; ca = g.cseen;
        g.other = a; g.nother = g.nseen;
        g.seen = b; g.cseen = cb; g.nseen = 0;
        kind = tops[pick(&g, 10)];
        gen_geometry(&g, kind, 0);
        b = g.seen; cb = g.cseen;
        write_case(&w);
    }
}

// ---- read

/// WKT, or WKB as hexadecimal digits, as the XML suites have both.
static GEOSGeometry *parse(GEOSWKTReader *wkt, GEOSWKBReader *wkb, const char *text) {
    size_t n = strlen(text);
    if (n && strspn(text, "0123456789abcdefABCDEF") == n) return GEOSWKBReader_readHEX_r(ctx, wkb, (const unsigned char *)text, n);
    return GEOSWKTReader_read_r(ctx, wkt, text);
}

static void read_text(void) {
    char *line = NULL;
    size_t cap = 0;
    ssize_t len;
    Words w = {0};
    GEOSWKTReader *wkt = GEOSWKTReader_create_r(ctx);
    GEOSWKBReader *wkb = GEOSWKBReader_create_r(ctx);
    while ((len = getline(&line, &cap, stdin)) > 0) {
        line[strcspn(line, "\r\n")] = 0;
        if (!*line || *line == '#') continue;
        char *rest = line, *name = strsep(&rest, "\t"), *ta = strsep(&rest, "\t"), *tb = strsep(&rest, "\t");
        if (!tb) fail("a line needs a name and two geometries, with tabs between them");
        GEOSGeometry *a = parse(wkt, wkb, ta), *b = parse(wkt, wkb, tb);
        w.n = 0;
        bool usable = a && b && geos_to(&w, a) && geos_to(&w, b);
        if (usable) write_case(&w);
        fprintf(stderr, "%s\t%s\n", usable ? "case" : "unread", name);
        GEOSGeom_destroy_r(ctx, a);
        GEOSGeom_destroy_r(ctx, b);
    }
}

// ---- run

static uint32_t matrix_code(const char *m) {
    uint32_t code = 0;
    for (int i = 0; i < 9; i++) code = 4 * code + (m[i] == 'F' ? 0 : (uint32_t)(m[i] - '0') + 1);
    return R_MATRIX + code;
}

static uint32_t call(int op, const GEOSGeometry *a, const GEOSGeometry *b) {
    typedef char (*Call)(GEOSContextHandle_t, const GEOSGeometry *, const GEOSGeometry *);
    static const Call calls[] = {GEOSIntersects_r, GEOSDisjoint_r, GEOSEquals_r, GEOSTouches_r, GEOSCrosses_r, GEOSWithin_r,
                                 GEOSContains_r, GEOSOverlaps_r, GEOSCovers_r, GEOSCoveredBy_r};
    if (!a || !b) return R_ERROR;
    if (op < RELATE) return (uint8_t)calls[op](ctx, a, b);
    if (op >= PATTERN) return (uint8_t)GEOSRelatePattern_r(ctx, a, b, PATTERNS[op - PATTERN]);
    char *m = GEOSRelate_r(ctx, a, b);
    if (!m) return R_ERROR;
    uint32_t code = matrix_code(m);
    GEOSFree_r(ctx, m);
    return code;
}

/// Faults for the self-test: PLANT is error:N, crash:N or hang:N, where N is a case of this run.
static void run(void) {
    const char *plant = getenv("PLANT");
    char what = plant ? plant[0] : 0;
    uint64_t where = plant && strchr(plant, ':') ? strtoull(strchr(plant, ':') + 1, NULL, 10) : 0;
    Words w = {0};
    for (uint64_t i = 0; read_case(&w); i++) {
        uint32_t out[NRESULTS];
        Cursor c = {w.at, w.at + w.n};
        GEOSGeometry *a = geos_from(&c), *b = geos_from(&c);
        if (c.at != c.end) fail("a case has words left over");
        for (int op = 0; op < NOPS; op++) {
            out[op] = call(op, a, b);
            out[NOPS + op] = call(op, b, a);
        }
        if (what && i == where) {
            if (what == 'c') abort();
            while (what == 'h') pause();
            out[TOUCHES] ^= 1;
        }
        if (write(1, out, sizeof out) != sizeof out) fail("cannot write a result");
        GEOSGeom_destroy_r(ctx, a);
        GEOSGeom_destroy_r(ctx, b);
    }
}

/// One call in a process of its own, for a case where GEOS crashes: only some of its calls do.
static void one(int k) {
    Words w = {0};
    if (k < 0 || k >= NRESULTS || !read_case(&w)) fail("one needs a result's number and a case");
    Cursor c = {w.at, w.at + w.n};
    GEOSGeometry *a = geos_from(&c), *b = geos_from(&c);
    uint32_t out = k < NOPS ? call(k, a, b) : call(k - NOPS, b, a);
    if (write(1, &out, sizeof out) != sizeof out) fail("cannot write a result");
}

// ---- wkt

static const char *const KINDS[] = {"POINT", "LINESTRING", "LINEARRING", "POLYGON", "MULTIPOINT", "MULTILINESTRING", "MULTIPOLYGON", "GEOMETRYCOLLECTION"};

static void print_ring(Cursor *c) {
    uint64_t n = next(c);
    if (!n) { printf("EMPTY"); return; }
    for (uint64_t i = 0; i < n; i++) {
        double x = f64(next(c)), y = f64(next(c));
        printf("%s%.17g %.17g", i ? ", " : "(", x, y);
    }
    printf(")");
}

static void print_geometry(Cursor *c, bool named) {
    uint64_t kind = next(c), n = next(c);
    if (kind > COLLECTION) fail("bad geometry header");
    if (named) printf("%s ", KINDS[kind]);
    if (kind <= LINEARRING) { print_ring(c); return; }
    if (n == 0 || (kind == POLYGON && n == 1 && c->at < c->end && *c->at == 0)) {
        if (n) next(c);
        printf("EMPTY");
        return;
    }
    for (uint64_t i = 0; i < n; i++) {
        printf(i ? ", " : "(");
        if (kind == POLYGON) print_ring(c);
        else print_geometry(c, kind == COLLECTION);
    }
    printf(")");
}

static void wkt(void) {
    Words w = {0};
    while (read_case(&w)) {
        Cursor c = {w.at, w.at + w.n};
        print_geometry(&c, true);
        printf("\t");
        print_geometry(&c, true);
        printf("\n");
    }
}

// ---- compare

static const char *text(uint32_t r, char *out) {
    static const char *const words[] = {"false", "true", "ERROR", "unsupported", "CRASH", "HANG"};
    if (r < R_MATRIX) return r <= R_HANG ? words[r] : "?";
    r -= R_MATRIX;
    for (int i = 8; i >= 0; i--, r >>= 2) out[i] = "F012"[r & 3];
    out[9] = 0;
    return out;
}

static bool fits(uint32_t matrix, const char *pattern) {
    matrix -= R_MATRIX;
    for (int i = 8; i >= 0; i--, matrix >>= 2) {
        uint32_t d = matrix & 3;
        char p = pattern[i];
        if (p == 'T' ? d == 0 : p == 'F' ? d != 0 : p != '*' && d != (uint32_t)(p - '0') + 1) return false;
    }
    return true;
}

/// True if GEOS's answers for one pair contradict each other.
static bool contradicts(const uint32_t *r) {
    const uint32_t *s = r + NOPS;
    for (int i = 0; i < NRESULTS; i++)
        if (r[i] == R_ERROR && i % NOPS < PATTERN) return false;  // an error is not an answer
    if (r[RELATE] < R_MATRIX || s[RELATE] < R_MATRIX) return false;
    uint32_t m = r[RELATE], disjoint = fits(m, "FF*FF****"), turned = 0;
    static const int turn[] = {0, 3, 6, 1, 4, 7, 2, 5, 8};
    for (int i = 0; i < 9; i++) turned = 4 * turned + (((m - R_MATRIX) >> (2 * (8 - turn[i]))) & 3);
    uint32_t covers = fits(m, "T*****FF*") || fits(m, "*T****FF*") || fits(m, "***T**FF*") || fits(m, "****T*FF*");
    return r[DISJOINT] != disjoint || r[INTERSECTS] != !disjoint || s[RELATE] != R_MATRIX + turned ||
           r[CONTAINS] != fits(m, "T*****FF*") || s[WITHIN] != r[CONTAINS] || r[COVERS] != covers || s[COVEREDBY] != r[COVERS];
}

static void compare(const char *left, const char *right) {
    FILE *f = fopen(left, "rb"), *g = fopen(right, "rb");
    if (!f || !g) fail("cannot open the results");
    uint32_t a[NRESULTS], b[NRESULTS];
    uint64_t cases = 0, match = 0, mismatch = 0, explained = 0, unsupported = 0, odd = 0;
    char ta[16], tb[16];
    for (;; cases++) {
        size_t n = fread(a, 1, sizeof a, f), m = fread(b, 1, sizeof b, g);
        if (n == 0 && m == 0) break;
        if (n != sizeof a || m != sizeof b) fail("the two results don't have the same length");
        odd += contradicts(a);
        for (int i = 0; i < NRESULTS; i++) {
            int op = i % NOPS;
            // Our own crash or hang is never a match, even where GEOS does the same.
            if (b[i] == R_UNSUPPORTED) unsupported++;
            else if (a[i] == b[i] && b[i] != R_CRASH && b[i] != R_HANG) match++;
            else if (a[i] == R_CRASH && b[i] == R_ERROR) explained++;  // decision 1 in known.md
            else {
                mismatch++;
                printf("mismatch %llu %s(%s) %s %s\n", (unsigned long long)cases, op < PATTERN ? NAMES[op] : PATTERNS[op - PATTERN],
                       i < NOPS ? "A,B" : "B,A", text(a[i], ta), text(b[i], tb));
            }
        }
    }
    printf("counts %llu %llu %llu %llu %llu %llu\n", (unsigned long long)cases, (unsigned long long)match,
           (unsigned long long)mismatch, (unsigned long long)explained, (unsigned long long)unsupported, (unsigned long long)odd);
}

// ---- valid and repair: GEOSisValid and GEOSMakeValid, against another program's answers

static void print_wkt(const char *label, const GEOSGeometry *g) {
    GEOSWKTWriter *w = GEOSWKTWriter_create_r(ctx);
    GEOSWKTWriter_setTrim_r(ctx, w, 1);
    char *text = g ? GEOSWKTWriter_write_r(ctx, w, g) : NULL;
    printf("  %s %.600s\n", label, text ? text : "(none)");
    if (text) GEOSFree_r(ctx, text);
    GEOSWKTWriter_destroy_r(ctx, w);
}

static bool seq_nonfinite(const GEOSGeometry *ring) {
    const GEOSCoordSequence *cs = GEOSGeom_getCoordSeq_r(ctx, ring);
    unsigned n = 0;
    GEOSCoordSeq_getSize_r(ctx, cs, &n);
    for (unsigned i = 0; i < n; i++) {
        double x, y;
        GEOSCoordSeq_getXY_r(ctx, cs, i, &x, &y);
        if (!isfinite(x) || !isfinite(y)) return true;
    }
    return false;
}

static bool has_nonfinite(const GEOSGeometry *g) {
    int kind = GEOSGeomTypeId_r(ctx, g);
    if (kind <= LINEARRING) return seq_nonfinite(g);
    if (kind == POLYGON) {
        if (seq_nonfinite(GEOSGetExteriorRing_r(ctx, g))) return true;
        for (int i = 0; i < GEOSGetNumInteriorRings_r(ctx, g); i++)
            if (seq_nonfinite(GEOSGetInteriorRingN_r(ctx, g, i))) return true;
        return false;
    }
    for (int i = 0; i < GEOSGetNumGeometries_r(ctx, g); i++)
        if (has_nonfinite(GEOSGetGeometryN_r(ctx, g, i))) return true;
    return false;
}

/// `ours` holds two 32-bit words for each case: 0 or 1, or 2 for an error.
static void compare_valid(const char *ours) {
    FILE *f = fopen(ours, "rb");
    if (!f) fail("cannot open the answers");
    Words w = {0};
    uint64_t cases = 0, match = 0, mismatch = 0;
    for (; read_case(&w); cases++) {
        Cursor c = {w.at, w.at + w.n};
        GEOSGeometry *g[2] = {geos_from(&c), NULL};
        g[1] = geos_from(&c);
        uint32_t got[2];
        if (fread(got, 4, 2, f) != 2) fail("the answers end too early");
        for (int k = 0; k < 2; k++) {
            uint32_t want = g[k] ? (uint32_t)(uint8_t)GEOSisValid_r(ctx, g[k]) : R_ERROR;
            if (want == got[k]) { match++; continue; }
            mismatch++;
            printf("mismatch %llu %c: GEOS %u, ours %u\n", (unsigned long long)cases, "AB"[k], want, got[k]);
            print_wkt("input", g[k]);
        }
        GEOSGeom_destroy_r(ctx, g[0]);
        GEOSGeom_destroy_r(ctx, g[1]);
    }
    printf("valid %llu cases: %llu match, %llu mismatch\n", (unsigned long long)cases, (unsigned long long)match, (unsigned long long)mismatch);
}

enum { REPAIRED, R_NONFINITE, R_THROWS, R_UNSETTLED, R_UNREAD, R_ROUNDING };

static bool seq_extreme(const GEOSGeometry *ring) {
    const GEOSCoordSequence *cs = GEOSGeom_getCoordSeq_r(ctx, ring);
    unsigned n = 0;
    GEOSCoordSeq_getSize_r(ctx, cs, &n);
    for (unsigned i = 0; i < n; i++) {
        double x, y;
        GEOSCoordSeq_getXY_r(ctx, cs, i, &x, &y);
        if ((x != 0 && !(fabs(x) >= 1e-100 && fabs(x) <= 1e100)) || (y != 0 && !(fabs(y) >= 1e-100 && fabs(y) <= 1e100))) return true;
    }
    return false;
}

/// Whether a coordinate other than zero is below 1e-100 or above 1e100, as the repair's `is_moderate` says.
static bool has_extreme(const GEOSGeometry *g) {
    if (!g) return false;
    int kind = GEOSGeomTypeId_r(ctx, g);
    if (kind <= LINEARRING) return seq_extreme(g);
    if (kind == POLYGON) {
        if (seq_extreme(GEOSGetExteriorRing_r(ctx, g))) return true;
        for (int i = 0; i < GEOSGetNumInteriorRings_r(ctx, g); i++)
            if (seq_extreme(GEOSGetInteriorRingN_r(ctx, g, i))) return true;
        return false;
    }
    for (int i = 0; i < GEOSGetNumGeometries_r(ctx, g); i++)
        if (has_extreme(GEOSGetGeometryN_r(ctx, g, i))) return true;
    return false;
}

/// A status word, then a count of words, then those words: a geometry if the status is REPAIRED.
static GEOSGeometry *read_answer(FILE *f, uint64_t *status) {
    uint64_t n = 0;
    if (fread(status, 8, 1, f) != 1 || fread(&n, 8, 1, f) != 1 || n > (1u << 28)) fail("bad answer header");
    Words w = {0};
    for (uint64_t i = 0; i < n; i++) push(&w, 0);
    if (fread(w.at, 8, n, f) != n) fail("an answer is cut short");
    GEOSGeometry *g = NULL;
    if (*status == REPAIRED) {
        Cursor c = {w.at, w.at + w.n};
        g = geos_from(&c);
        if (!g || c.at != c.end) fail("an answer isn't a geometry that GEOS takes");
    }
    free(w.at);
    return g;
}

/// Exactly equal after both are normalized, member types included.
static bool same(GEOSGeometry *a, GEOSGeometry *b) {
    GEOSNormalize_r(ctx, a);
    GEOSNormalize_r(ctx, b);
    Words x = {0}, y = {0};
    bool ok = geos_to(&x, a) && geos_to(&y, b) && x.n == y.n;
    for (size_t i = 0; ok && i < x.n; i++) {
        // Bits, except that the two zeros are equal.
        double u = f64(x.at[i]), v = f64(y.at[i]);
        ok = x.at[i] == y.at[i] || (u == 0 && v == 0);
    }
    free(x.at);
    free(y.at);
    return ok;
}

/// `ours` holds an answer for A and then one for B of each case, as `read_answer` reads them.
bool floating_union_fails(const void *a, const void *b);  // floating.cpp

typedef struct { double from[2], to[2]; } Half;

static int by_from(const void *a, const void *b) {
    const Half *p = a, *q = b;
    for (int i = 0; i < 2; i++)
        if (p->from[i] != q->from[i]) return p->from[i] < q->from[i] ? -1 : 1;
    return 0;
}

/// Whether two edges of these lines leave a point almost on one line, as `has_sliver` in repair/src/make.rt says.
static bool has_sliver(const GEOSGeometry *lines) {
    size_t n = 0, cap = 0;
    Half *halves = NULL;
    for (int i = 0; i < GEOSGetNumGeometries_r(ctx, lines); i++) {
        const GEOSGeometry *line = GEOSGetGeometryN_r(ctx, lines, i);
        if (GEOSGeomTypeId_r(ctx, line) != LINE) continue;
        const GEOSCoordSequence *cs = GEOSGeom_getCoordSeq_r(ctx, line);
        unsigned size = 0;
        GEOSCoordSeq_getSize_r(ctx, cs, &size);
        for (unsigned k = 1; k < size; k++) {
            Half h;
            GEOSCoordSeq_getXY_r(ctx, cs, k - 1, &h.from[0], &h.from[1]);
            GEOSCoordSeq_getXY_r(ctx, cs, k, &h.to[0], &h.to[1]);
            if (n + 2 > cap) halves = realloc(halves, (cap = cap ? 2 * cap : 64) * sizeof *halves);
            halves[n++] = h;
            halves[n++] = (Half){{h.to[0], h.to[1]}, {h.from[0], h.from[1]}};
        }
    }
    if (n) qsort(halves, n, sizeof *halves, by_from);
    bool found = false;
    for (size_t i = 0; i < n && !found; i++)
        for (size_t j = i + 1; j < n && !by_from(&halves[i], &halves[j]) && !found; j++) {
            const Half *p = &halves[i], *q = &halves[j];
            double ax = p->to[0] - p->from[0], ay = p->to[1] - p->from[1];
            double bx = q->to[0] - p->from[0], by = q->to[1] - p->from[1];
            double scale = fmax(fmax(fmax(fabs(p->from[0]), fabs(p->from[1])), fmax(fabs(p->to[0]), fabs(p->to[1]))),
                                fmax(fabs(q->to[0]), fabs(q->to[1])));
            double longest = fmax(fmax(fabs(ax), fabs(ay)), fmax(fabs(bx), fabs(by)));
            found = ax * bx + ay * by > 0 && fabs(ax * by - ay * bx) <= 16 * 0x1p-52 * scale * longest;
        }
    free(halves);
    return found;
}

/// Whether GEOS itself shows the reason for this refusal, in an invalid part of `g`. See known.md.
static bool is_explained(const GEOSGeometry *g, uint64_t status) {
    int kind = GEOSGeomTypeId_r(ctx, g);
    if (kind == COLLECTION || kind == MULTILINE) {
        for (int i = 0; i < GEOSGetNumGeometries_r(ctx, g); i++)
            if (is_explained(GEOSGetGeometryN_r(ctx, g, i), status)) return true;
        return false;
    }
    bool is_area = kind == POLYGON || kind == MULTIPOLYGON;
    if ((!is_area && kind != LINE) || GEOSisEmpty_r(ctx, g) || (is_area && GEOSisValid_r(ctx, g) == 1)) return false;
    // The same union that MakeValid cuts with.
    GEOSGeometry *lines = is_area ? GEOSBoundary_r(ctx, g) : GEOSGeom_clone_r(ctx, g);
    const GEOSGeometry *first = lines;
    if (GEOSGeomTypeId_r(ctx, lines) == MULTILINE)
        for (int i = GEOSGetNumGeometries_r(ctx, lines); i-- > 0;)
            if (!GEOSisEmpty_r(ctx, GEOSGetGeometryN_r(ctx, lines, i))) first = GEOSGetGeometryN_r(ctx, lines, i);
    double x, y;
    GEOSCoordSeq_getXY_r(ctx, GEOSGeom_getCoordSeq_r(ctx, first), 0, &x, &y);
    GEOSGeometry *point = GEOSGeom_createPointFromXY_r(ctx, x, y);
    bool found;
    if (status == R_UNSETTLED && floating_union_fails(lines, point)) {
        found = true;
    } else {
        GEOSGeometry *cut = GEOSUnion_r(ctx, lines, point);
        found = cut && (status == R_ROUNDING ? has_extreme(cut) : is_area && has_sliver(cut));
        GEOSGeom_destroy_r(ctx, cut);
    }
    GEOSGeom_destroy_r(ctx, point);
    GEOSGeom_destroy_r(ctx, lines);
    return found;
}

/// GEOS's repair. If there is none, NULL and the reason, where R_THROWS is the only one that comes from GEOS's repair.
/// GEOS crashes or hangs on some shapes that are not finite or are extreme, so it isn't asked: known.md. But it returns a
/// copy of a valid input, and GEOSisValid ends also where GEOSMakeValid doesn't.
static GEOSGeometry *geos_repair(const GEOSGeometry *g, const GEOSMakeValidParams *params, uint64_t *status) {
    *status = !g ? R_UNREAD : has_nonfinite(g) ? R_NONFINITE : has_extreme(g) && GEOSisValid_r(ctx, g) != 1 ? R_ROUNDING : REPAIRED;
    GEOSGeometry *fixed = *status == REPAIRED ? GEOSMakeValidWithParams_r(ctx, g, params) : NULL;
    if (*status == REPAIRED && !fixed) *status = R_THROWS;
    return fixed;
}

static void compare_repair(const char *ours) {
    FILE *f = fopen(ours, "rb");
    if (!f) fail("cannot open the answers");
    Words w = {0};
    uint64_t cases = 0, match = 0, mismatch = 0, both_fail = 0, nonfinite = 0, unsettled = 0, rounding = 0, unread = 0;
    GEOSMakeValidParams *params = GEOSMakeValidParams_create_r(ctx);
    GEOSMakeValidParams_setMethod_r(ctx, params, GEOS_MAKE_VALID_LINEWORK);
    for (; read_case(&w); cases++) {
        Cursor c = {w.at, w.at + w.n};
        GEOSGeometry *g[2] = {geos_from(&c), NULL};
        g[1] = geos_from(&c);
        for (int k = 0; k < 2; k++) {
            uint64_t status, geos_status;
            GEOSGeometry *got = read_answer(f, &status);
            GEOSGeometry *want = geos_repair(g[k], params, &geos_status);
            bool ok;
            if (geos_status == R_UNREAD) ok = status == R_UNREAD, unread += ok;
            else if (geos_status == R_NONFINITE) ok = status == R_NONFINITE, nonfinite += ok;
            // An earlier member of a collection can give another error first.
            else if (geos_status == R_ROUNDING) ok = status != REPAIRED && status != R_UNREAD, rounding += ok;
            else if (!want) ok = status != REPAIRED && status != R_UNREAD, both_fail += ok;
            else if (got) ok = same(want, got);
            else if (status == R_UNSETTLED) ok = is_explained(g[k], status), unsettled += ok;
            else if (status == R_ROUNDING) ok = is_explained(g[k], status), rounding += ok;
            else ok = false;
            if (ok) match++;
            else {
                mismatch++;
                printf("mismatch %llu %c: ours %s\n", (unsigned long long)cases, "AB"[k],
                       status == REPAIRED ? "a geometry" : status == R_NONFINITE ? "NonFinite" : status == R_THROWS ? "Throws"
                       : status == R_UNSETTLED ? "Unsettled" : status == R_ROUNDING ? "Rounding" : "unread");
                print_wkt("input", g[k]);
                print_wkt("GEOS ", want);
                print_wkt("ours ", got);
            }
            GEOSGeom_destroy_r(ctx, got);
            GEOSGeom_destroy_r(ctx, want);
        }
        GEOSGeom_destroy_r(ctx, g[0]);
        GEOSGeom_destroy_r(ctx, g[1]);
    }
    GEOSMakeValidParams_destroy_r(ctx, params);
    uint64_t refused = nonfinite + unsettled + rounding;
    printf("repair %llu shapes: %llu equal, %llu both fail, %llu unread, %llu refused (%llu nonfinite, %llu unsettled, %llu rounding), "
           "%llu mismatch\n",
           (unsigned long long)(2 * cases), (unsigned long long)(match - both_fail - refused - unread), (unsigned long long)both_fail,
           (unsigned long long)unread, (unsigned long long)refused, (unsigned long long)nonfinite, (unsigned long long)unsettled,
           (unsigned long long)rounding, (unsigned long long)mismatch);
}

/// GEOS's own repairs, in the format that `read_answer` reads. A stand-in for `cli repair`, but never R_UNSETTLED.
static void repair(void) {
    Words w = {0};
    GEOSMakeValidParams *params = GEOSMakeValidParams_create_r(ctx);
    GEOSMakeValidParams_setMethod_r(ctx, params, GEOS_MAKE_VALID_LINEWORK);
    while (read_case(&w)) {
        Cursor c = {w.at, w.at + w.n};
        for (int k = 0; k < 2; k++) {
            GEOSGeometry *g = geos_from(&c);
            uint64_t status;
            GEOSGeometry *fixed = geos_repair(g, params, &status);
            Words out = {0};
            if (fixed && !geos_to(&out, fixed)) fail("GEOS made a type that is out of scope");
            uint64_t head[2] = {status, out.n};
            if (fwrite(head, 8, 2, stdout) != 2 || fwrite(out.at, 8, out.n, stdout) != out.n) fail("cannot write a repair");
            free(out.at);
            GEOSGeom_destroy_r(ctx, fixed);
            GEOSGeom_destroy_r(ctx, g);
        }
    }
    GEOSMakeValidParams_destroy_r(ctx, params);
}

// ---- Timing, in step with cli/src/bench.rs

static double nanos(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1e9 + (double)t.tv_nsec;
}

static uint32_t call_prepared(int op, const GEOSPreparedGeometry *a, const GEOSGeometry *b) {
    switch (op) {
    case INTERSECTS: return GEOSPreparedIntersects_r(ctx, a, b);
    case COVERS: return GEOSPreparedCovers_r(ctx, a, b);
    case RELATE: {
        char *m = GEOSPreparedRelate_r(ctx, a, b);
        uint32_t r = m ? matrix_code(m) : R_ERROR;
        GEOSFree_r(ctx, m);
        return r;
    }
    default: fail("no prepared call for this");
    }
    return R_ERROR;
}

typedef struct {
    GEOSGeometry *a, *b;
    bool is_new;  // A differs from the one before
} Pair;

static uint64_t pass(const Pair *pairs, size_t n, int op, bool prepared) {
    uint64_t sum = 0;
    const GEOSPreparedGeometry *ready = NULL;
    for (size_t i = 0; i < n; i++) {
        uint32_t r;
        if (prepared) {
            if (pairs[i].is_new) {
                if (ready) GEOSPreparedGeom_destroy_r(ctx, ready);
                ready = GEOSPrepare_r(ctx, pairs[i].a);
            }
            r = call_prepared(op, ready, pairs[i].b);
        } else {
            r = call(op, pairs[i].a, pairs[i].b);
        }
        sum = 31 * sum + r;
    }
    if (ready) GEOSPreparedGeom_destroy_r(ctx, ready);
    return sum;
}

enum { PASSES = 12, WARM_UP = 2 };

// One block of pairs for each thread, with a context and geometries of its own, as in batch/src/lib.rt.
typedef struct {
    GEOSContextHandle_t ctx;
    Pair *pairs;
    uint32_t *results;
    size_t n;
    int op;
} Block;

static void *fill(void *arg) {
    const Block *b = arg;
    ctx = b->ctx;
    for (size_t i = 0; i < b->n; i++) b->results[i] = call(b->op, b->pairs[i].a, b->pairs[i].b);
    return NULL;
}

/// The vertices of two geometries with one part each, and some more.
static size_t work(const Words *w) { return (w->n > 6 ? (w->n - 6) / 2 : 0) + 200; }

/// Each pass starts the threads, as a batch does.
static void bench_threads(int op, size_t threads) {
    Words *cases = NULL;
    size_t n = 0, cap = 0;
    for (;; n++) {
        if (n == cap) cases = realloc(cases, (cap = cap ? 2 * cap : 64) * sizeof *cases);
        cases[n] = (Words){0};
        if (!read_case(&cases[n])) break;
    }
    if (!threads || !n) fail("no threads or no cases");
    size_t left = 0, first = 0, blocks = 0;
    for (size_t i = 0; i < n; i++) left += work(&cases[i]);
    uint32_t *results = calloc(n, sizeof *results);
    Pair *pairs = calloc(n, sizeof *pairs);
    Block *all = calloc(threads, sizeof *all);
    pthread_t *ids = calloc(threads, sizeof *ids);
    GEOSContextHandle_t mine = ctx;
    for (size_t others = threads; others > 0 && first < n; others--) {
        size_t share = left / others, done = 0, count = 0;
        while (first + count < n && (others == 1 || done < share)) done += work(&cases[first + count++]);
        left -= done;
        ctx = GEOS_init_r();
        for (size_t i = first; i < first + count; i++) {
            Cursor c = {cases[i].at, cases[i].at + cases[i].n};
            pairs[i].a = geos_from(&c);
            pairs[i].b = geos_from(&c);
            if (!pairs[i].a || !pairs[i].b) fail("a bad geometry");
            free(cases[i].at);
        }
        all[blocks++] = (Block){ctx, pairs + first, results + first, count, op};
        first += count;
    }
    uint64_t sum = 0;
    int repeat = 1;
    for (int i = -1; i < PASSES; i++) {
        double start = nanos();
        for (int r = 0; r < repeat; r++) {
            for (size_t k = 1; k < blocks; k++)
                if (pthread_create(&ids[k], NULL, fill, &all[k])) fail("no thread");
            fill(&all[0]);
            for (size_t k = 1; k < blocks; k++) pthread_join(ids[k], NULL);
            uint64_t found = 0;
            for (size_t k = 0; k < n; k++) found = 31 * found + results[k];
            if (i >= 0 && found != sum) fail("a result changed");
            sum = found;
        }
        double all_of = nanos() - start;
        if (i < 0) repeat = all_of < 2e7 ? (int)(2e7 / all_of) : 1;
        if (i >= WARM_UP) printf("%f\n", all_of / ((double)repeat * (double)n));
    }
    printf("%llu\n", (unsigned long long)sum);
    ctx = mine;
}

static void bench(int op, bool prepared) {
    Words w = {0};
    uint64_t *before = NULL;
    size_t length = 0, n = 0, cap = 0;
    Pair *pairs = NULL;
    while (read_case(&w)) {
        if (n == cap) pairs = realloc(pairs, (cap = cap ? 2 * cap : 64) * sizeof *pairs);
        Cursor c = {w.at, w.at + w.n};
        GEOSGeometry *a = geos_from(&c);
        size_t words = (size_t)(c.at - w.at);
        bool same = before && words == length && !memcmp(before, w.at, words * sizeof *before);
        GEOSGeometry *b = geos_from(&c);
        if (!a || !b) fail("a bad geometry");
        if (same) {
            GEOSGeom_destroy_r(ctx, a);
        } else {
            before = realloc(before, words * sizeof *before);
            memcpy(before, w.at, words * sizeof *before);
            length = words;
        }
        pairs[n] = (Pair){same ? pairs[n - 1].a : a, b, !same};
        n++;
    }
    double start = nanos();
    uint64_t sum = pass(pairs, n, op, prepared);
    double once = nanos() - start;
    int repeat = once < 2e7 ? (int)(2e7 / once) : 1;
    for (int i = 0; i < PASSES; i++) {
        start = nanos();
        for (int k = 0; k < repeat; k++)
            if (pass(pairs, n, op, prepared) != sum) fail("a result changed");
        double each = (nanos() - start) / ((double)repeat * (double)n);
        if (i >= WARM_UP) printf("%f\n", each);
    }
    printf("%llu\n", (unsigned long long)sum);
}

/// GEOSMakeValid (linework) on each invalid geometry with finite and moderate coordinates, as `cli bench-repair`.
static uint64_t pass_repair(GEOSGeometry **shapes, size_t n, const GEOSMakeValidParams *params) {
    uint64_t sum = 0;
    for (size_t i = 0; i < n; i++) {
        GEOSGeometry *fixed = GEOSMakeValidWithParams_r(ctx, shapes[i], params);
        sum = sum * 31 + (fixed ? (uint64_t)GEOSGetNumGeometries_r(ctx, fixed) : 0);
        GEOSGeom_destroy_r(ctx, fixed);
    }
    return sum;
}

static void bench_repair(void) {
    Words w = {0};
    size_t n = 0, cap = 0;
    GEOSGeometry **shapes = NULL;
    while (read_case(&w)) {
        Cursor c = {w.at, w.at + w.n};
        for (int k = 0; k < 2; k++) {
            GEOSGeometry *g = geos_from(&c);
            if (!g || has_nonfinite(g) || has_extreme(g) || GEOSisValid_r(ctx, g) != 0) {
                GEOSGeom_destroy_r(ctx, g);
                continue;
            }
            if (n == cap) shapes = realloc(shapes, (cap = cap ? 2 * cap : 64) * sizeof *shapes);
            shapes[n++] = g;
        }
    }
    fprintf(stderr, "%zu shapes\n", n);
    GEOSMakeValidParams *params = GEOSMakeValidParams_create_r(ctx);
    GEOSMakeValidParams_setMethod_r(ctx, params, GEOS_MAKE_VALID_LINEWORK);
    double start = nanos();
    uint64_t sum = pass_repair(shapes, n, params);
    double once = nanos() - start;
    int repeat = once < 2e7 ? (int)(2e7 / once) : 1;
    for (int i = 0; i < PASSES; i++) {
        start = nanos();
        for (int k = 0; k < repeat; k++)
            if (pass_repair(shapes, n, params) != sum) fail("a result changed");
        double each = (nanos() - start) / ((double)repeat * (double)n);
        if (i >= WARM_UP) printf("%f\n", each);
    }
    printf("%llu\n", (unsigned long long)sum);
    GEOSMakeValidParams_destroy_r(ctx, params);
}

static bool has(int argc, char **argv, const char *word) {
    for (int i = 5; i < argc; i++)
        if (!strcmp(argv[i], word)) return true;
    return false;
}

int main(int argc, char **argv) {
    const char *mode = argc > 1 ? argv[1] : "";
    if (strncmp(GEOSversion(), PINNED, strlen(PINNED))) {
        fprintf(stderr, "oracle: GEOS is %s, and the tests need %s\n", GEOSversion(), PINNED);
        return 3;
    }
    ctx = GEOS_init_r();
    if (!strcmp(mode, "gen") && argc >= 5)
        gen(strtoull(argv[2], NULL, 10), strtoull(argv[3], NULL, 10), strtoull(argv[4], NULL, 10), has(argc, argv, "nonfinite"), has(argc, argv, "dense"));
    else if (!strcmp(mode, "read")) read_text();
    else if (!strcmp(mode, "run")) run();
    else if (!strcmp(mode, "one") && argc == 3) one(atoi(argv[2]));
    else if (!strcmp(mode, "wkt")) wkt();
    else if (!strcmp(mode, "bench") && argc == 5 && !strcmp(argv[3], "threads")) bench_threads(atoi(argv[2]), strtoull(argv[4], NULL, 10));
    else if (!strcmp(mode, "bench") && argc >= 3) bench(atoi(argv[2]), argc > 3);
    else if (!strcmp(mode, "compare") && argc == 4) compare(argv[2], argv[3]);
    else if (!strcmp(mode, "compare-valid") && argc == 3) compare_valid(argv[2]);
    else if (!strcmp(mode, "compare-repair") && argc == 3) compare_repair(argv[2]);
    else if (!strcmp(mode, "repair")) repair();
    else if (!strcmp(mode, "bench-repair") && argc == 2) bench_repair();
    else fail("usage: oracle gen|read|run|repair|one|wkt|bench|compare, see the top of oracle.c");
    if (fflush(stdout)) fail("cannot write the output");
    GEOS_finish_r(ctx);
    return 0;
}
