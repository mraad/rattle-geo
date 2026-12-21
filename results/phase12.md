# Phase 12: threads inside one pair

**No.** The plan keeps them only if one call is at least 2 times as fast on 8 threads, with identical output. The planned split gained
1.50 times at most. So the library has no such code. For many pairs, `batch/` uses threads: see [phase11.md](phase11.md).

2026-12-20 (UTC) on the benchmark machine: Intel Xeon Platinum 8559C, processors 0 to 7, each on a core of its own. One process, medians of nine passes, in
milliseconds. `relate` only: `intersects` stops at the first crossing it finds, so threads have little to share there.

## Where the time of one call goes

- **Build:** copies the edges, cuts them into runs, and makes the tree of A.
- **Search:** finds the pairs of A and B that meet. This is what the plan splits.
- **Own:** finds where each geometry meets itself near those pairs. Two single polygons without holes don't need it.
- **Sort** and **nodes:** sorts the records by point, and evaluates each point.

The last column is the limit if the search took no time to split: 1 / (1 - share + share / 8). A gain of 2 needs a share of 57%.

| Pair | Vertices each | `relate` | Build | Search | Own | Sort | Nodes | Search, share | Best gain of the plan's split |
|---|--:|--:|--:|--:|--:|--:|--:|--:|--:|
| area/area, nested | 10,000 | 0.167 | 0.124 | 0.027 | 0 | 0 | 0 | 16% | 1.16 |
| area/area, nested | 100,000 | 2.43 | 2.04 | 0.287 | 0 | 0 | 0 | 12% | 1.12 |
| area/area, nested | 1,000,000 | 23.2 | 18.9 | 3.55 | 0.255 | 0 | 0 | 15% | 1.15 |
| area/area, few crossings | 10,000 | 0.236 | 0.183 | 0.044 | 0 | 0 | 0.001 | 19% | 1.19 |
| area/area, few crossings | 100,000 | 3.28 | 2.8 | 0.356 | 0 | 0 | 0.002 | 11% | 1.11 |
| area/area, few crossings | 1,000,000 | 49.3 | 44.1 | 3.61 | 0.904 | 0 | 0.002 | 7% | 1.07 |
| area/area, many crossings | 10,000 | 5.18 | 0.513 | 2.55 | 0 | 0.995 | 0.944 | 49% | 1.76 |
| area/area, many crossings | 100,000 | 54 | 5.41 | 25.7 | 0 | 13.4 | 9.44 | 48% | 1.72 |
| area/area, many crossings | 1,000,000 | 683 | 74.6 | 304 | 0.727 | 200 | 93.8 | 45% | 1.64 |
| area/line, random walk | 10,000 | 0.14 | 0.114 | 0.011 | 0 | 0 | 0 | 8% | 1.07 |
| area/line, random walk | 100,000 | 2.41 | 2.19 | 0.048 | 0 | 0 | 0 | 2% | 1.02 |
| area/line, random walk | 1,000,000 | 21.5 | 19.3 | 0.566 | 0.283 | 0 | 0 | 3% | 1.02 |
| line/line, many crossings | 10,000 | 12.7 | 0.462 | 2.54 | 7.89 | 0.696 | 0.903 | 20% | 1.21 |
| line/line, many crossings | 100,000 | 147 | 4.81 | 26.1 | 93.6 | 11.4 | 9.03 | 18% | 1.18 |
| line/line, many crossings | 1,000,000 | 1,808 | 63.8 | 316 | 1,123 | 188 | 90.5 | 17% | 1.18 |
| multipolygon/multipolygon, grid | 10,000 | 3.12 | 0.361 | 0.816 | 1.63 | 0.101 | 0.141 | 26% | 1.30 |
| multipolygon/multipolygon, grid | 100,000 | 43.7 | 3.93 | 9.37 | 21.4 | 1.48 | 1.47 | 21% | 1.23 |

Few crossings leave little to search, and the build takes 74% to 91%. Many crossings move the time to the steps after the search.

## The trial

Both versions gave the same sections in the same order, and the same matrix, as one thread. They leave out the ends of lines and the one point of each ring
that `relate` also locates, which flatters their gains a little.

- **Plan:** splits the search, joins the records in order, and goes on with one thread.
- **Wide:** also splits the own meetings, the sort and the nodes.

| Pair | Vertices each | 1 thread | Plan, 2 | Plan, 8 | Gain | Wide, 2 | Wide, 8 | Gain |
|---|--:|--:|--:|--:|--:|--:|--:|--:|
| area/area, nested | 10,000 | 0.146 | 0.167 | 0.233 | 0.63 | 0.194 | 0.485 | 0.29 |
| area/area, nested | 100,000 | 2.17 | 2.08 | 2.05 | 1.06 | 2.16 | 2.31 | 0.94 |
| area/area, nested | 1,000,000 | 22.7 | 21 | 19.9 | 1.14 | 21.1 | 20.2 | 1.12 |
| area/area, few crossings | 10,000 | 0.211 | 0.244 | 0.283 | 0.75 | 0.258 | 0.565 | 0.38 |
| area/area, few crossings | 100,000 | 2.97 | 2.89 | 2.83 | 1.05 | 2.91 | 3.11 | 0.95 |
| area/area, few crossings | 1,000,000 | 47.1 | 46.2 | 44.6 | 1.06 | 46.1 | 45.5 | 1.04 |
| area/area, many crossings | 10,000 | 4.97 | 4.04 | 3.37 | 1.47 | 3.21 | 2.53 | 1.97 |
| area/area, many crossings | 100,000 | 52.9 | 42.7 | 35.3 | 1.50 | 33.9 | 17.8 | 2.98 |
| area/area, many crossings | 1,000,000 | 685 | 577 | 480 | 1.43 | 531 | 343 | 2.00 |
| area/line, random walk | 10,000 | 0.27 | 0.317 | 0.372 | 0.72 | 0.352 | 0.723 | 0.37 |
| area/line, random walk | 100,000 | 3.56 | 3.65 | 3.74 | 0.95 | 3.68 | 4.01 | 0.89 |
| area/line, random walk | 1,000,000 | 44.4 | 44.2 | 44.2 | 1.01 | 44.3 | 44.5 | 1.00 |
| line/line, many crossings | 10,000 | 12.4 | 12 | 11.2 | 1.11 | 10 | 7.8 | 1.60 |
| line/line, many crossings | 100,000 | 145 | 137 | 127 | 1.14 | 110 | 75.5 | 1.92 |
| line/line, many crossings | 1,000,000 | 1,806 | 1,718 | 1,602 | 1.13 | 1,464 | 1,035 | 1.74 |
| multipolygon/multipolygon, grid | 10,000 | 3.03 | 2.86 | 2.7 | 1.12 | 2.51 | 2.37 | 1.28 |
| multipolygon/multipolygon, grid | 100,000 | 37.5 | 33.5 | 30.6 | 1.22 | 27.7 | 21 | 1.79 |

The trial builds a tree of B for each pair with a line, which `relate` does only if something is near. So area/line takes longer here, with any number of threads.

The wide version reaches 2 to 3 only where two polygons cross about as often as they have vertices, and not at each size. It loses time at 10,000 vertices with few
crossings. It would also bring threads into crates that are proved to end, and Rattle can't prove that for threads. So it isn't
worth its code. Someone with many such pairs gets more from `batch/`, which gained 5 to 7 times on 8 threads.

## What else came up

- **A slow sort, now fixed.** Two rings with 1,000,000 vertices and few crossings took 836 ms, since our copy of `std::sort` had no heapsort for lists that
  rise and then fall. The times above are from after the fix.
- **GEOS is faster for two lines that cross at almost each vertex:** 10.8, 110 and 1,150 ms, against our 12.7, 147 and 1,810. The own meetings take most of that.
  It is also 3% faster for few crossings with 100,000 and 1,000,000 vertices (3.17 and 47.6 ms). In the other pairs we are 1.1 to 9.7 times as fast.
