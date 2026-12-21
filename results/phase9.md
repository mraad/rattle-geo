# Phase 9: index and prepared geometry

2026-12-19 on the benchmark machine: Intel Xeon Platinum 8559C, 96 CPUs, Ubuntu 24.04. One core for one process.

- **Rattle:** commit `3237c149` of the compiler, `o3 = True`, proofs on.
- **GEOS:** 3.15.1, release build. `parity/oracle.c` calls it through the C API, built with GCC 13.3 and `-O2`.
- **Method:** `bench/bench.py 3`. Three rounds in which the programs take turns, each with two passes to warm up and ten that
  are timed. The table has the medians. Both programs gave the same checksum of answers for each row.
- **Prepared:** A is prepared once for 10 others, and that time is in the numbers. So with large shapes they are mostly about
  building the index, and a prepared A can be slower than a plain one.

A ratio below 1 is a miss of the target, "no slower than GEOS". Plain calls have none, though `intersects` for lines with 10,000
vertices is a tie. Prepared calls have eight: five with 10 vertices (0.85 to 0.94), `covers` for areas with 1,000 (0.84), and
`intersects` for lines with 100 and 10,000 (0.96 and 0.98).

Not in the table: lines that cross themselves at random. There we took about 1.2 times as long as GEOS, and 1.8 times in the
worst of 3,000 cases (`oracle gen 90 0 3000 dense`, measured once on another machine).

Load before: 1.50. Microseconds for a call, and how many times faster Rattle is.

| Pair | Vertices | Question | Rattle | GEOS | Ratio | Rattle, prepared | GEOS, prepared | Ratio |
|---|--:|---|--:|--:|--:|--:|--:|--:|
| area/area | 10 | intersects | 0.606 | 1.41 | 2.32 | 0.498 | 0.811 | 1.63 |
| area/area | 10 | covers | 0.201 | 0.4 | 1.99 | 0.189 | 0.219 | 1.16 |
| area/area | 10 | relate | 1.71 | 4.01 | 2.35 | 1.47 | 3.52 | 2.40 |
| area/area | 100 | intersects | 1.12 | 2.28 | 2.04 | 0.866 | 2.2 | 2.54 |
| area/area | 100 | covers | 0.381 | 0.628 | 1.65 | 0.389 | 0.436 | 1.12 |
| area/area | 100 | relate | 4.56 | 8.03 | 1.76 | 3.97 | 7.05 | 1.78 |
| area/area | 1,000 | intersects | 6.71 | 9.8 | 1.46 | 5.22 | 9.97 | 1.91 |
| area/area | 1,000 | covers | 1.58 | 1.96 | 1.24 | 2.42 | 2.04 | 0.84 |
| area/area | 1,000 | relate | 24.8 | 29.5 | 1.19 | 20 | 25.7 | 1.29 |
| area/area | 10,000 | intersects | 133 | 146 | 1.10 | 101 | 156 | 1.55 |
| area/area | 10,000 | covers | 21.4 | 22.9 | 1.07 | 37.6 | 61.5 | 1.64 |
| area/area | 10,000 | relate | 231 | 318 | 1.37 | 192 | 239 | 1.24 |
| area/line | 10 | intersects | 0.375 | 0.702 | 1.87 | 0.317 | 0.297 | 0.94 |
| area/line | 10 | covers | 0.149 | 0.271 | 1.82 | 0.143 | 0.123 | 0.85 |
| area/line | 10 | relate | 1.3 | 2.38 | 1.83 | 1.15 | 2.27 | 1.98 |
| area/line | 100 | intersects | 0.702 | 1.44 | 2.05 | 0.593 | 1.33 | 2.25 |
| area/line | 100 | covers | 0.433 | 1.24 | 2.86 | 0.445 | 0.454 | 1.02 |
| area/line | 100 | relate | 4.42 | 9.05 | 2.05 | 4.21 | 8.99 | 2.14 |
| area/line | 1,000 | intersects | 4.95 | 7.66 | 1.55 | 4.2 | 10.4 | 2.48 |
| area/line | 1,000 | covers | 3.3 | 18.3 | 5.55 | 4.45 | 5.82 | 1.31 |
| area/line | 1,000 | relate | 15.6 | 42.8 | 2.74 | 15.2 | 45 | 2.96 |
| area/line | 10,000 | intersects | 51.4 | 59.9 | 1.17 | 63.6 | 108 | 1.70 |
| area/line | 10,000 | covers | 126 | 517 | 4.11 | 142 | 163 | 1.15 |
| area/line | 10,000 | relate | 171 | 707 | 4.14 | 186 | 730 | 3.92 |
| line/line | 10 | intersects | 0.339 | 0.455 | 1.34 | 0.254 | 0.218 | 0.86 |
| line/line | 10 | covers | 0.0564 | 0.136 | 2.40 | 0.0434 | 0.0945 | 2.18 |
| line/line | 10 | relate | 0.742 | 1.54 | 2.07 | 0.622 | 1.38 | 2.22 |
| line/line | 100 | intersects | 0.933 | 1.32 | 1.42 | 0.711 | 0.679 | 0.96 |
| line/line | 100 | covers | 0.0493 | 0.12 | 2.43 | 0.0365 | 0.0803 | 2.20 |
| line/line | 100 | relate | 2.15 | 4.99 | 2.32 | 1.83 | 4.81 | 2.63 |
| line/line | 1,000 | intersects | 1.57 | 1.62 | 1.03 | 1.35 | 1.57 | 1.16 |
| line/line | 1,000 | covers | 0.169 | 0.351 | 2.08 | 0.103 | 0.307 | 2.98 |
| line/line | 1,000 | relate | 4.02 | 14.5 | 3.60 | 3.79 | 14.3 | 3.77 |
| line/line | 10,000 | intersects | 6.22 | 6.21 | 1.00 | 14.8 | 14.4 | 0.98 |
| line/line | 10,000 | covers | 0.0418 | 0.098 | 2.34 | 0.0304 | 0.0549 | 1.81 |
| line/line | 10,000 | relate | 8.1 | 66 | 8.15 | 15.9 | 65.9 | 4.14 |
| area/point | 10 | intersects | 0.123 | 0.232 | 1.88 | 0.103 | 0.0923 | 0.90 |
| area/point | 10 | covers | 0.126 | 0.287 | 2.28 | 0.108 | 0.0967 | 0.90 |
| area/point | 10 | relate | 0.185 | 0.525 | 2.84 | 0.148 | 0.449 | 3.03 |
| area/point | 100 | intersects | 0.201 | 0.403 | 2.01 | 0.135 | 0.249 | 1.85 |
| area/point | 100 | covers | 0.205 | 0.459 | 2.24 | 0.138 | 0.254 | 1.84 |
| area/point | 100 | relate | 0.26 | 0.7 | 2.69 | 0.177 | 0.607 | 3.43 |
| area/point | 1,000 | intersects | 0.534 | 1.02 | 1.91 | 0.239 | 1.84 | 7.68 |
| area/point | 1,000 | covers | 0.54 | 1.08 | 2.00 | 0.242 | 1.86 | 7.70 |
| area/point | 1,000 | relate | 0.63 | 1.4 | 2.22 | 0.308 | 2.51 | 8.16 |
| area/point | 10,000 | intersects | 6.03 | 12.9 | 2.13 | 1.64 | 50 | 30.55 |
| area/point | 10,000 | covers | 6.03 | 12.9 | 2.14 | 1.64 | 50 | 30.44 |
| area/point | 10,000 | relate | 6.1 | 13.2 | 2.17 | 1.69 | 47.4 | 28.02 |

Load after: 1.13.
