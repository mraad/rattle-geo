# How to use rattle-geo

The library answers one kind of question: how do two shapes relate in the plane? It has the ten OGC predicates, such as `contains` and
`touches`, and the matrix behind them, with the answers of GEOS 3.15.1.

1. [Use it in your project](#1-use-it-in-your-project)
2. [Make shapes](#2-make-shapes)
3. [Ask questions](#3-ask-questions)
4. [Ask many questions](#4-ask-many-questions)
5. [Know the limits](#5-know-the-limits)
6. [Example: which time zone is each point in?](#6-example-which-time-zone-is-each-point-in)
7. [Use it from a chat](#7-use-it-from-a-chat)

For small programs that you can run right away, see [examples/](../examples/README.md).

## 1. Use it in your project

You need x86-64 Linux, Bazelisk, and Rattle at the commit in the [README](../README.md#setup). Then make these four files in a new folder,
next to a copy of this repo's `.bazelversion`.

`.bazelrc` says where Rattle and this repo are:

```
common --override_module=rattle=/path/to/rattle/rattle
common --override_module=rattle-geo=/path/to/rattle-geo
build --incompatible_strict_action_env
```

`MODULE.bazel`:

```
module(name = "my_project")

bazel_dep(name = "rattle")
bazel_dep(name = "rattle-geo")
```

`BUILD.bazel`, with `o3` for an optimized program:

```
load("@rattle//bazel:rules.bzl", "rattle_binary")

rattle_binary(
    name = "my_project",
    o3 = True,
    deps = [
        "@rattle//library/std",
        "@rattle-geo//batch",
        "@rattle-geo//geometry",
        "@rattle-geo//index",
        "@rattle-geo//relate",
    ],
)
```

`src/main.rs` is your program. The `.rs` means Rattle's Rust dialect, so you can write it as Rust. Use `.rt` for plain Rattle, if you want
proofs of your own: [proved](../examples/proved/src/main.rt) is an example. Then run it:

```
bazel run //:my_project
```

## 2. Make shapes

A `Builder` takes a shape step by step. `finish` checks it as GEOS does, so an open ring is an error here and not a wrong answer later.

```rust
use geometry::geom::{Builder, Geom, Kind};

let mut to = Builder::new();
to.begin(Kind::Polygon);
to.ring(); // the shell, and then a ring for each hole
for (x, y) in [(0.0, 0.0), (4.0, 0.0), (4.0, 4.0), (0.0, 4.0), (0.0, 0.0)] {
    to.vertex(x, y);
}
to.end();
let square: Geom = to.finish().expect("a closed ring");
```

| Shape | Calls between `begin` and `end` |
|---|---|
| `Point` | `ring`, and one `vertex` |
| `Line`, `LinearRing` | `ring`, and each `vertex` |
| `Polygon` | for each ring, shell first: `ring`, and each `vertex`. The last one is the first one again |
| `MultiPoint`, `MultiLine`, `MultiPolygon`, `Collection` | each member, with its own `begin` and `end` |

Leave out each `vertex` for an empty shape.

**From files:** the library reads no format. [examples/shapes](../examples/shapes/src/wkb.rs) has a reader for WKB, which PostGIS, Shapely
and GeoParquet write. Copy it into your project.

## 3. Ask questions

```rust
use relate::engine::{Predicate, relate, relate_pattern, test};

let is_inside = test(Predicate::Within, &point, &square); // Ok(true): the point is within the square
let matrix = relate(&point, &square).expect("a matrix").cells(); // nine numbers, row by row
let matches = relate_pattern(&point, &square, b"T*F**F***"); // Ok(true): the pattern of `within`
```

Read a predicate from left to right: `test(Within, a, b)` asks if `a` is within `b`.

| Predicate | True if |
|---|---|
| `Intersects`, `Disjoint` | they share a point, or none |
| `Contains`, `Within` | one has all of the other, and their interiors meet |
| `Covers`, `CoveredBy` | one has all of the other. The border counts too |
| `Touches` | they meet, but their interiors don't |
| `Crosses` | they go through each other, as a line and a polygon do |
| `Overlaps` | they have the same dimension, and share a part, but each has more |
| `Equals` | they have the same points |

For a point and a polygon, the choice is about the border: `Contains` leaves it out, while `Covers` and `Intersects` have it.

In the matrix, the rows are the interior, boundary and exterior of `a`, and the columns those of `b`. 0 stands for nothing, 1 for points,
2 for lines and 3 for areas. GEOS writes the same as `F`, `0`, `1` and `2`.

**Errors:** each answer is a `Result`.

| Error | Why |
|---|---|
| `NonFinite` | The answer depends on a coordinate that is infinite or not a number |
| `BadPattern` | A pattern doesn't have nine symbols, or has an unknown one |
| `EmptyLine` | A collection with an empty line and no other line met an empty shape. GEOS crashes here: see [known.md](../parity/known.md) |
| `Fault` | A fault in this library. No test has ever seen it. Please report it |

**Repair a shape first:** GEOS answers about an invalid shape as it is, so a polygon that crosses itself can give an answer that you don't
expect. `@rattle-geo//repair` has `is_valid`, with the answer of `GEOSisValid`, and `repair`, with the result of `GEOSMakeValid` and its
default rule, `linework`. Add `"@rattle-geo//repair"` to the `deps`.

```rust
use repair::make::repair;
use repair::valid::is_valid;

// A hole that reaches out of its shell: the part outside becomes an area of its own.
let fixed = if is_valid(&shape) == Ok(true) { shape } else { repair(&shape).expect("a repair") };
let is_inside = test(Predicate::Within, &point, &fixed).expect("an answer");
```

A valid shape comes back as it is. An invalid one is cut where it crosses itself, and equal parts are kept once. The rings then make an area.
Its border goes, and the parts that are left make an area again: that one is taken out where the result has it, and added where it doesn't, and so
on until no ring is left. Lines and points that fall out of the area stay in the result too, so it can be a collection.
[examples/repaired](../examples/repaired/src/main.rs) shows a point that is within the shape only after the repair.

| Error of `repair` | Why |
|---|---|
| `NonFinite` | A coordinate is infinite or not a number. GEOS gives odd shapes there, or crashes |
| `Throws` | GEOS throws here too, as for an invalid point or linear ring |
| `Unsettled` | The cut edges still cross after the first cut, or two edges leave a point almost on one line. GEOS can move points there, which this library doesn't copy |
| `Rounding` | The shape is invalid, and a coordinate other than 0 is below 1e-100 or above 1e100 in size. GEOS's arithmetic underflows or overflows there |
| `Fault` | A fault in this library. Please report it |

The parity test counts these apart from the equal results. [known.md](../parity/known.md) gives the reason for each, and how often it
came up.

## 4. Ask many questions

**One shape, many others:** prepare it. Then it keeps an index of its edges from one question to the next.

```rust
use relate::engine::{Predicate, Prepared};

let prepared = Prepared::new(&square);
for point in &points {
    let is_inside = prepared.test(Predicate::Contains, point).expect("an answer");
}
```

This pays off for a large shape and many questions. With only ten questions, it can be slower than not preparing: see
[the times](../results/final.md).

**Many pairs:** use `batch`, which splits them over threads. The answers are in the order of the pairs, and don't depend on the number of
threads.

```rust
use batch::{Pair, Threads};

let pairs: Vec<Pair<'_>> = points.iter().map(|point| (&square, point)).collect();
let answers = batch::test(Predicate::Contains, &pairs, Threads::AtMost(8));
```

It doesn't prepare shapes. So for many points in a few large polygons, `Prepared` is the better choice.

**Many shapes against many:** first find the pairs whose boxes meet, with the `Tree` in `@rattle-geo//index`, and ask only about those. The
[time zone example](#6-example-which-time-zone-is-each-point-in) does that.

## 5. Know the limits

- **The plane is flat.** Longitude and latitude are just x and y here, as in GEOS. An edge between two points is straight on the map, and not a great
  circle. A shape that crosses the 180th meridian has to be cut there first.
- **Only x and y.** There is no z or m, no distance, no buffer and no reprojection.
- **Questions don't repair.** A polygon that crosses itself gets the answer of GEOS, which may not be what you expect. Call
  `repair` first: see [section 3](#3-ask-questions).
- **Many lines through one point take much memory,** since each pair of them is kept. 1,000 lines from one point took 275 MB, and twice as many
  take about four times as much. The proofs don't cover memory: without enough of it, the program ends.
- **Parity is tested, not proved.** The build proves that the library has no undefined behavior, and that a call ends and never panics. That the
  answers equal those of GEOS comes from [tests](../results/final.md).
- **Rattle is a research preview,** without maintenance. Treat this as an experiment.

## 6. Example: which time zone is each point in?

**The data:** 27,742 polygons with 2.2 million vertices, for 418 time zones, and 1,000,000 random points with a longitude and a latitude. Each
point also has the zone that it should be in, or none at sea. The data isn't in this repo. Yours works too, if it is GeoParquet with WKB
in a column `Shape`, and has the columns `OBJECTID` and `TZID`.

**The program:** [examples/point_in_polygon](../examples/point_in_polygon/src/main.rs). These are its main lines:

```rust
let tree = Tree::new(&polygons, |polygon| polygon.elems[0].envelope);
let prepared: Vec<Prepared<'_>> = polygons.iter().map(Prepared::new).collect();
for (row, point) in points.iter().enumerate() {
    tree.near(&point.elems[0].envelope, &mut |at| -> Result<bool, Error> {
        if prepared[at].test(Predicate::Intersects, point)? {
            found.push(at);
        }
        Ok(true) // go on, since a point on a border is in several polygons
    })
```

**Step 1.** Take 10,000 of the points at random, and write everything as WKB. This and step 3 need [uv](https://docs.astral.sh/uv/).

```
uv run --with pyarrow examples/point_in_polygon/prepare.py Polygons.parquet Points.parquet build/pip 10000
```

**Step 2.** Find the polygons of each point. Each line of `hits.csv` has the row of a point and that of a polygon.

```
bazel build //examples/point_in_polygon
bazel-bin/examples/point_in_polygon/point_in_polygon build/pip/polygons.wkb build/pip/points.wkb > build/pip/hits.csv
```

**Step 3.** Let GEOS answer the same question, and compare.

```
uv run --with shapely examples/point_in_polygon/check.py build/pip
```

```
GEOS 3.15.1: 10,000 points, 27,742 polygons
in one polygon: 3,385, in several: 0, in none: 6,615
hits: 3,385 from Rattle, 3,385 from GEOS, 0 that only one of them has
zones in the data: 10,000 points agree, 0 don't
```

The check is independent: GEOS reads the same bytes, but finds the polygons with its own tree. It also compares each point with the zone in the
data, and exits with an error if a hit differs from GEOS. `answers.csv` has a line for each point: its coordinates, its polygons, and the zone from
Rattle, GEOS and the data.

Shapely brings a GEOS of its own, which can be older. To use your GEOS 3.15.1 instead, set `GEOS_CONFIG` to its `geos-config`, set
`LD_LIBRARY_PATH` to its `lib`, and add `--no-binary-package shapely` after `uv run`. The results here are from that one.

**The results,** on one core of an Intel Xeon Platinum 8559C, 2026-12-20:

| Points | Hits | Not as GEOS | Not as the data | Reading | Finding |
|---|--:|--:|--:|--:|--:|
| 10,000 at random | 3,385 | 0 | 0 | 64 ms | 25 ms |
| All 1,000,000 | 339,900 | 0 | 0 | 283 ms | 969 ms |
| 20,000 vertices of the polygons | 24,674 | 0 | 0 | 65 ms | 64 ms |

The last row is the hard one, since all of its points are on a border: 4,673 of them are in several polygons. Finding includes
the tree and the preparation.

## 7. Use it from a chat

[server/](../server/README.md) has an MCP server, so that a chat such as Claude Code can make shapes and ask about them. GEOS makes the
shapes: buffer, cut, split and dissolve. rattle-geo repairs them and answers the questions, on a machine with Rattle. The server runs
anywhere, also on a Mac.

A chat can then go: buffer the pipeline by 500 m, dissolve the zones, cut them to the block, and ask whether the zone covers the well.

**Repair first, then ask.** An invalid shape gets the answers of GEOS, which may not be what you expect. Two squares that overlap make
an invalid multipolygon, and a point in the overlap is inside it. After `repair`, the overlap is a gap, by the linework rule of GEOS:

```
test contains parcels tree        true        by rattle-geo
repair parcels -> fixed           MultiPolygon, area 64, valid    by rattle-geo repair
test contains fixed tree          false       by rattle-geo
```

So look at what the repair made: `show` gives its area and validity. To keep the overlap, dissolve the squares as two shapes instead.

