# Phase 10: four segments at a time

2026-12-20 (UTC) on the benchmark machine, with the machine and method of [phase 9](phase9.md): `bench/bench.py 3` on the code before
and after. Microseconds for a call of Rattle with plain geometries.

**Kept.** The rule was set before the first measurement: each `area/point` row with 1,000 and 10,000 vertices at least 1.2 times
faster, and no other row more than 5% slower. Those six got 2.0 to 3.0 times faster. In the first run, five other numbers broke the
rule: see "disturbed" below.

The filter skips four segments together if each of them lies clearly to one side of the point. All others go through the same
code as before, in the same order.

| Pair | Vertices | Question | Before | After | Times faster |
|---|--:|---|--:|--:|--:|
| area/area | 1,000 | intersects | 5.72 | 4.62 | 1.24 |
| area/area | 1,000 | covers | 1.32 | 1.23 | 1.07 |
| area/area | 1,000 | relate | 21.6 | 21 | 1.03 |
| area/area | 10,000 | intersects | 116 | 115 | 1.01 |
| area/area | 10,000 | covers | 16.9 | 16.2 | 1.04 |
| area/area | 10,000 | relate | 201 | 200 | 1.00 |
| area/line | 1,000 | intersects | 3.67 | 3.2 | 1.15 |
| area/line | 1,000 | covers | 2.55 | 2.24 | 1.14 |
| area/line | 1,000 | relate | 13.2 | 12.6 | 1.05 |
| area/line | 10,000 | intersects | 45.2 | 39 | 1.16 |
| area/line | 10,000 | covers | 107 | 101 | 1.06 |
| area/line | 10,000 | relate | 146 | 140 | 1.04 |
| line/line | 1,000 | intersects | 1.02 | 1.03 | 0.99 |
| line/line | 1,000 | covers | 0.113 | 0.0648 | 1.74 |
| line/line | 1,000 | relate | 3.24 | 3.02 | 1.07 |
| line/line | 10,000 | intersects | 4.15 | 4.16 | 1.00 |
| line/line | 10,000 | covers | 0.0312 | 0.0313 | 1.00 |
| line/line | 10,000 | relate | 5.29 | 4.93 | 1.07 |
| area/point | 1,000 | intersects | 0.532 | 0.209 | 2.55 |
| area/point | 1,000 | covers | 0.529 | 0.211 | 2.51 |
| area/point | 1,000 | relate | 0.611 | 0.303 | 2.02 |
| area/point | 10,000 | intersects | 6.03 | 2.01 | 3.00 |
| area/point | 10,000 | covers | 6.03 | 2.02 | 2.99 |
| area/point | 10,000 | relate | 6.09 | 2.09 | 2.91 |

- **Prepared geometries** gain nothing: their index already leaves only a few segments. All their rows are within 5% of before, except
  for the disturbed ones below.
- **Rows that were disturbed.** `intersects` and `covers` for `area/point` with 10 vertices took twice as long in this run, plain and
  prepared. So did GEOS in the same minute. Six more runs on two cores gave 0.106 to 0.108 plain (before: 0.111 and 0.112) and 0.096 to 0.098
  prepared (before: 0.100 and 0.101). Plain `relate` there was 5.4% slower at first (0.175), and 1.8% in the six runs (0.169, before: 0.166).
- **Not tried:** the search for pairs of edges, which takes most of the time for areas and lines. Its data isn't laid out for vectors.
