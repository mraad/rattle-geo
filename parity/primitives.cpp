/* GEOS's orientation, segment intersection and ring direction, for `parity/run.sh --primitives`.
 *
 *   primitives gen SEED START COUNT   writes cases: four points, as eight doubles
 *   primitives run                    reads cases, and writes eight 64-bit words for each
 *
 * The words: orientation of p1 p2 q1; ring direction of p1 p2 q1 q2 p1; what p1 p2 and q1 q2 share
 * (0 nothing, 1 an end, 2 a proper crossing, 3 an overlap); the one or two points; 0. ERROR replaces
 * a result where GEOS throws. This uses GEOS's C++ classes, since its C API hides the kind and the
 * second point. A NaN has one bit pattern here.
 */
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <limits>
#include <geos/algorithm/LineIntersector.h>
#include <geos/algorithm/Orientation.h>
#include <geos/geom/Coordinate.h>
#include <geos/geom/CoordinateSequence.h>
#include <geos/version.h>

using geos::algorithm::LineIntersector;
using geos::algorithm::Orientation;
using geos::geom::Coordinate;
using geos::geom::CoordinateSequence;

static_assert(GEOS_VERSION_MAJOR == 3 && GEOS_VERSION_MINOR == 15 && GEOS_VERSION_PATCH == 1, "needs GEOS 3.15.1");

static const uint64_t ERROR = 9;

static uint64_t bits(double v) {
	uint64_t w = 0x7FF8000000000000u;
	if (!std::isnan(v)) memcpy(&w, &v, 8);
	return w;
}

static uint64_t state;
static uint64_t rnd() {  // splitmix64
	uint64_t z = state += 0x9E3779B97F4A7C15u;
	z = (z ^ z >> 30) * 0xBF58476D1CE4E5B9u;
	z = (z ^ z >> 27) * 0x94D049BB133111EBu;
	return z ^ z >> 31;
}
static int pick(int n) { return (int)(rnd() % (uint64_t)n); }
static double unit() { return (double)(rnd() >> 11) * 0x1p-53; }
static double nudge(double v) {
	for (int n = pick(5); n > 0; n--) v = std::nextafter(v, pick(2) ? INFINITY : -INFINITY);
	return v;
}

static void make(uint64_t seed, uint64_t k, double p[8]) {
	state = seed * 0xD1342543DE82EF95u ^ k * 0x2545F4914F6CDD1Du;
	rnd();
	if (pick(16) == 0) {  // any bits: huge, tiny, infinity and NaN
		for (int i = 0; i < 8; i++) { uint64_t w = rnd(); memcpy(&p[i], &w, 8); }
		return;
	}
	static const double scales[] = {1, 1.0 / 3, 0.1, 111319.49079327358, 1e-9, 1e155, 1e-170, 1e300};
	double sx = scales[pick(8)], sy = pick(4) ? sx : scales[pick(5)];
	double ox = pick(2) ? 0 : (unit() - 0.5) * 360, oy = pick(2) ? 0 : (unit() - 0.5) * 180;
	if (sx > 1e100 || sx < 1e-100) ox = oy = 0;
	if (pick(2)) {  // a small lattice: shared ends, flat tops, overlaps and exact touches
		int n = 2 + pick(6);
		for (int i = 0; i < 8; i++) p[i] = i % 2 ? oy + (pick(2 * n) - n) * sy : ox + (pick(2 * n) - n) * sx;
	} else {  // the second segment has ends on or near the line of the first
		double ax = ox + unit() * sx, ay = oy + unit() * sy, dx = (unit() - 0.5) * sx, dy = (unit() - 0.5) * sy;
		p[0] = ax, p[1] = ay, p[2] = ax + dx, p[3] = ay + dy;
		for (int i = 4; i < 8; i += 2) {
			double t = pick(4) ? unit() * 2 - 0.5 : pick(3);
			p[i] = ax + t * dx, p[i + 1] = ay + t * dy;
			if (i == 6 && pick(2)) p[i] = ox + unit() * sx, p[i + 1] = oy + unit() * sy;
		}
	}
	if (pick(2)) for (int i = 0; i < 8; i++) if (pick(2)) p[i] = nudge(p[i]);
	if (pick(64) == 0) p[pick(8)] = pick(2) ? std::numeric_limits<double>::quiet_NaN() : pick(2) ? INFINITY : -INFINITY;
	if (pick(2)) for (int i = 0; i < 4; i++) std::swap(p[i], p[i + 4]);
}

int main(int argc, char **argv) {
	if (argc == 5 && !strcmp(argv[1], "gen")) {
		uint64_t seed = strtoull(argv[2], nullptr, 10), start = strtoull(argv[3], nullptr, 10);
		for (uint64_t k = start, end = start + strtoull(argv[4], nullptr, 10); k < end; k++) {
			double p[8];
			make(seed, k, p);
			fwrite(p, 8, 8, stdout);
		}
		return 0;
	}
	if (argc != 2 || strcmp(argv[1], "run")) return 3;
	double d[8];
	while (fread(d, 8, 8, stdin) == 8) {
		Coordinate p1(d[0], d[1]), p2(d[2], d[3]), q1(d[4], d[5]), q2(d[6], d[7]);
		uint64_t out[8] = {0};
		try { out[0] = (uint64_t)(int64_t)Orientation::index(p1, p2, q1); } catch (const std::exception &) { out[0] = ERROR; }
		try {
			CoordinateSequence ring(0u, false, false);
			for (const Coordinate &c : {p1, p2, q1, q2, p1}) ring.add(c.x, c.y);
			out[1] = Orientation::isCCW(&ring);
		} catch (const std::exception &) { out[1] = ERROR; }
		try {
			LineIntersector li;
			li.computeIntersection(p1, p2, q1, q2);
			size_t n = li.getIntersectionNum();
			out[2] = n == 0 ? 0 : n == 2 ? 3 : li.isProper() ? 2 : 1;
			for (size_t i = 0; i < n; i++) {
				out[3 + 2 * i] = bits(li.getIntersection(i).x);
				out[4 + 2 * i] = bits(li.getIntersection(i).y);
			}
		} catch (const std::exception &) { out[2] = ERROR; }
		fwrite(out, 8, 8, stdout);
	}
	return 0;
}
