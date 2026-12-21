# Known GEOS behavior, and decisions

The reference is the unprepared C API of GEOS 3.15.1 **on x86-64**. A result that differs from it
is a mismatch, unless a decision here covers it.

| # | Case | What GEOS does | What we do | Decided |
|---|---|---|---|---|
| 1 | [#1594](https://github.com/libgeos/geos/issues/1594): an empty geometry against a collection with an empty line or polygon and a point | `relate` and `FF*FF****` stop the process. This is about 1 random case in 8,000 | Return an error. The harness counts it as "explained" | PLAN.md, question 1, 2026-12-19 |
| 2 | #1594 (wrong answers), [#1596](https://github.com/libgeos/geos/issues/1596), [#1627](https://github.com/libgeos/geos/issues/1627) | Returns a wrong answer | Return the same answer | PLAN.md, question 1, 2026-12-19 |

## Odd behavior that we copy

- An empty `MULTILINESTRING` or `POLYGON` in a collection still raises its dimension. So `POINT EMPTY`
  against `GEOMETRYCOLLECTION (POLYGON EMPTY, POINT (1 1))` gives `FFFFFF212`.
- A line whose x values are all NaN has an envelope that is infinite in x.
- A pattern of the wrong length is an error only if the envelopes don't settle the answer. The missing
  symbols count as `F` for that: for two points apart, `T` gives false and `*` an error.
- A point with a NaN has a null envelope, so `equals` finds it equal to an empty point and to any other point
  with a NaN.
- A line of length zero counts as a point, but not if an empty polygon is in the same collection.
- `intersects` is false for a line of length zero that lies on another line, though the matrix has `0` for
  the two interiors. GEOS skips line ends for `intersects`, and such a line has no segment to find later.
- Once one line end is found outside the other geometry, lines farther away are skipped, so the order of the lines
  matters. `MULTILINESTRING ((10 10, 11 10, 11 11, 10 10), (20 20, 21 21))` against `POINT (0 0)` gives
  `FF1FFF0F2`. With the lines swapped it gives `FF1FF00F2`, which is right.
- `intersects` has a shortcut for rectangles, and GEOS takes `POLYGON ((1 0, 1 2, 2 2, 1 2, 1 0))` for one. So
  that spike both intersects `POINT (2 0)` and is disjoint from it.
- With a hole outside its shell, GEOS leaves out edges that are away from the box that both geometries share, and
  so it can miss a point where they touch. The box of such a polygon is only that of its shell.
- If products overflow (near 1e155) or underflow (near 1e-170), all segments nearby look as if they were on one
  line, and the matrix depends on the order in which GEOS compares them. For one geometry's own segments that is
  the order of the leaves of its tree, even that of equal items in `std::sort` of GNU's C++ library. We use the
  same order (`index/src/sort.rt`). GEOS built with another C++ library could answer differently here.
- With an infinity or a NaN, a predicate can have an answer while `relate` is an error. GEOS fails at the first
  such point that it tests, but stops once the answer is settled. So the order of its steps matters, and we keep it:
  the order of points and lines, the tree of boxes (`index/src/tree.rt`), and the places where it asks if the
  answer is settled. For a pattern, GEOS finds it settled later than it could: not while an earlier `T` is open.
- A NaN is equal to any number when GEOS sorts points. What it then finds in a `std::set` or `std::map` depends on
  the tree inside, so `geometry/src/points.rt` copies the tree of GNU's C++ library for such input.
- The symbols `t` and `f` are allowed in a pattern, but match nothing.

## Repair: where we return an error instead of GEOS's answer

`repair` follows `GEOSMakeValid` with the linework rule. `parity/run.sh --repair` doesn't fail on
these cases, but counts them as refused, apart from the equal ones. With seeds 4 and 5, 19% of 739,088 shapes were
refused: 10.6% NonFinite, 4.8% Rounding and 3.7% Unsettled. The random shapes aim at such cases.

- **NonFinite**: any NaN or infinity, checked before validity. GEOS throws for some of them, gives odd shapes for others, such as
  `GEOMETRYCOLLECTION (LINESTRING (0 0, Inf 0), POINT (1 1))`, and returns a line with a NaN unchanged. On x86-64
  it crashes for `POLYGON ((2 3, 2 3, 1 5, 2 3), (4 5, NaN 3, 4 5))` (segmentation fault, also with an error
  handler; on the Mac it throws). So the oracle doesn't call GEOS for such input.
- **Unsettled**: GEOS gives up on floating point and snaps points together, which we don't copy. Two signs of that:
  - The cut edges still cross after the floating noder.
  - Two edges leave a node so close together that the far end of one is within 16 units in the last place of the
    other's line. An overlay in the rounds can then throw "Result area inconsistent with overlay operation", since
    rounding hides so small an area, and the snapping after it removes the sliver: the union of the two valid triangles
    `POLYGON ((0.19999999999999998 1.7999999999999996, 0.2 1.7999999999999998, 0.2 1.7999999999999996, 0.19999999999999998 1.7999999999999996))`
    and `POLYGON ((0.1 1.0999999999999999, 0.19999999999999998 1.7999999999999996, 0.2 1.7999999999999996, 0.1 1.0999999999999999))`
    is `POLYGON EMPTY`. Seed 3 had 3 such mismatches, at 0.06, 0.03 and 0 units. GEOS doesn't snap at each sliver, so
    this also refuses shapes that we could repair the same way. The bound is a choice from tests, not a proof: a bound
    of 1 unit refuses 2,639 of 61,398 random shapes, and 16 units 2,780.
- **Rounding**: an invalid input with a coordinate other than zero below 1e-100 or above 1e100, or such a
  coordinate in the cut edges. A valid input comes back as it is, also at such a scale. There
  products in GEOS's orientation test underflow or overflow, and its repair depends on the order of its overlays,
  which ours doesn't follow. GEOS doesn't return at all for some of them, as for
  `GEOMETRYCOLLECTION (MULTIPOLYGON (((4e+155 0, 4e+155 4e+155, 4e+155 3.0000000000000001e+155, 4.9999999999999999e+155 4.9999999999999999e+155, 2e+155 1e+155, 0 4.9999999999999999e+155, 4e+155 0))), LINESTRING (2e+155 1e+155, 4.9999999999999999e+155 0, 6.0000000000000003e+155 4.9999999999999999e+155, 6.0000000000000003e+155 4.9999999999999999e+155, 6.0000000000000003e+155 4.9999999999999999e+155, 2e+155 0, 2e+155 0, 6.0000000000000003e+155 0), POLYGON EMPTY)`,
  so the oracle doesn't call it for such input. Without the Rounding error, seed 1 had 56 mismatches and 3 faults in 21,544 repairs, all at such
  scales. The bounds keep every product in the orientation test and its double-double steps in range.
- The test checks the reason for each Unsettled and Rounding on GEOS's side: `parity/floating.cpp` repeats the cut
  without the snapping, and `oracle.c` looks for a sliver or an extreme coordinate in GEOS's cut edges. A refusal
  without such a reason is a mismatch.
- **Throws**: where GEOS throws, as for an invalid point or linear ring, or a polygon whose first ring is a lone
  point beside an area ("Overlay input is mixed-dimension").

## GEOS differs between machines

GEOS 3.15.1 from Homebrew on an arm64 Mac gives other answers than our builds on two x86-64 machines
(Xeon 8559C with gcc 13, Xeon E5-1620 v3 with gcc 11), which agree with each other. Seed 1 has 30 such
cases in 200,000: 29 with coordinates near 1e155, where products overflow, and one near 1e-170, where
they underflow. None is at an ordinary scale. The cause in GEOS's code isn't known yet.

So compare only with GEOS on x86-64, which is where Rattle runs. Use the Mac for quick checks.

## Inputs left out

- Files with more than 250,000 characters for a pair. `xml2cases.py` prints their names.
- Curve types.
