# Audit of 2026-12-20

An audit of the whole repo found no wrong answer. It led to these changes. The library still skips no proof, and the new code needed no handwritten one.

- **Gate:** it refuses a build file that has the word `proved`, `unproved` or `axioms`. Before, `proved = False` on `cli` went unnoticed. It also runs `--self-test` and
  `--primitives`, and looks for fused operations in the real program. That replaces `probes/`.
- **A prepared geometry and a rectangle:** `intersects` uses the strips of the prepared one. Before, it went through all edges.
- **A prepared multipolygon:** a tree of boxes finds the members near a point. Before, it went through all of them, as it still does if
  a collection has other polygons beside it.
- **Polygons of a collection that touch:** only rings whose box has the point are copied.

`./gate.sh HOST`: all clean, with 1,860,000 random cases, 2,000,000 primitives and 17 new fixed cases.

## Times

The benchmark machine, one core, medians, in microseconds for a call. Prepared rows have 200 rectangles near the corners of a ring's box, which is the worst case, or 300 to 1,000 points.

| Question | Size | Before | After | GEOS |
|---|--:|--:|--:|--:|
| Prepared ring, `intersects` with a small rectangle | 100 vertices | 0.917 | 0.332 | 0.481 |
| | 1,000 | 7.51 | 0.391 | 0.700 |
| | 10,000 | 71.9 | 0.513 | 5.34 |
| | 100,000 | 693 | 1.38 | 53.9 |
| Prepared multipolygon of squares, `intersects` with a point | 100 squares | 0.350 | 0.230 | 0.158 |
| | 1,000 | 2.87 | 0.870 | 0.698 |
| | 10,000 | 28.4 | 8.61 | 9.34 |
| Collection of touching squares, `relate` with a line | 100 squares | 1,560 | 942 | 1,460 |
| | 400 | 14,000 | 5,300 | 11,100 |
| | 1,600 | 163,000 | 39,600 | 120,000 |

Up to 1,000 squares, GEOS is still faster for a prepared multipolygon.

## What got slower

Measured in turns with the old program, in microseconds:

| Plain call | Before | After | GEOS |
|---|--:|--:|--:|
| line/line, 10,000 vertices, `intersects` | 4.17 | 5.39 | 6.21 |
| line/line, 10,000, `relate` | 4.9 | 6.2 | 66 |
| area/area, 10,000, `covers` | 15.8 | 17.9 | 22.9 |
| Ring of 10,000, `intersects` with a small rectangle | 72 | 81.7 | 217 |

This seems to come from where the compiler puts the code, not from more work. `place_after`, where the last two spend their time, has the same instructions in both programs and only
starts at another address. `Edges::new`, for the lines, has as many instructions as before. So another change can move these times again, either way.
