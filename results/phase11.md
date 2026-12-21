# Phase 11: batches on many threads

2026-12-20 (UTC) on the benchmark machine: Intel Xeon Platinum 8559C, 48 cores with two threads each, Ubuntu 24.04. `bench/threads.py 3`.

- **Same work for both:** GEOS 3.15.1 gets the same pairs, cut into the same blocks. Each of its threads has a context and
  geometries of its own. Both programs start their threads in each pass, and gave the same checksum of answers.
- **"Threads" is the most that a program may use.** GEOS uses all of them. Rattle picks fewer if the batch is too small for them,
  with the rule below.
- **One thread for each core up to 48.** With 96, two share a core.

Rattle is faster in all rows but three. Those have 48 threads and take 2 to 3 milliseconds: `intersects` and `relate` for 2,000 pairs
with 1,000 vertices (0.99 and 0.88), and `intersects` for the mixed sizes (0.95). GEOS gains more from threads there, though it starts
slower.

## How many threads

Starting a thread took about 15 microseconds. So n threads take about work / n + start * n, which is least where n * n = work / start.
Measured with the limit switched off, in microseconds for a batch of `intersects`:

| Batch | 1 thread | 2 | 4 | 8 | 48 |
|---|--:|--:|--:|--:|--:|
| 50 area/area, 10 vertices | 26 | 33 | 62 | 107 | 645 |
| 100 area/area, 10 vertices | 56 | 46 | 72 | 120 | 646 |
| 1,600 area/area, 10 vertices | 961 | 489 | 325 | 274 | 762 |
| 8 area/area, 1,000 vertices | 38 | 42 | 97 | 127 | 147 |
| 16 area/area, 1,000 vertices | 81 | 60 | 106 | 173 | 276 |
| 128 area/area, 1,000 vertices | 975 | 544 | 412 | 380 | 840 |

`batch/src/lib.rt` estimates the work from the vertices. Points far from a polygon take less than it thinks, so a small batch of those
can lose some 20 microseconds to a thread that it didn't need.

## Times

Load before: 2.56. Milliseconds for a batch, and how many times faster than on one thread.

| Pairs | Question | Threads | Rattle | Gain | GEOS | Gain | GEOS / Rattle |
|---|---|--:|--:|--:|--:|--:|--:|
| 50,000 area/area, 10 vertices | intersects | 1 | 31.9 | 1.0 | 74.3 | 1.0 | 2.33 |
| 50,000 area/area, 10 vertices | intersects | 2 | 17.5 | 1.8 | 39.1 | 1.9 | 2.23 |
| 50,000 area/area, 10 vertices | intersects | 8 | 5.61 | 5.7 | 10.1 | 7.3 | 1.81 |
| 50,000 area/area, 10 vertices | intersects | 48 | 2.58 | 12.4 | 2.93 | 25.3 | 1.14 |
| 50,000 area/area, 10 vertices | intersects | 96 | 2.75 | 11.6 | 3.68 | 20.2 | 1.33 |
| 50,000 area/area, 10 vertices | relate | 1 | 93 | 1.0 | 220 | 1.0 | 2.37 |
| 50,000 area/area, 10 vertices | relate | 2 | 47.6 | 2.0 | 116 | 1.9 | 2.43 |
| 50,000 area/area, 10 vertices | relate | 8 | 12.9 | 7.2 | 29.3 | 7.5 | 2.27 |
| 50,000 area/area, 10 vertices | relate | 48 | 4.17 | 22.3 | 6.07 | 36.3 | 1.45 |
| 50,000 area/area, 10 vertices | relate | 96 | 5.16 | 18.0 | 6.33 | 34.8 | 1.23 |
| 20,000 area/line, 100 | intersects | 1 | 20.8 | 1.0 | 43.5 | 1.0 | 2.09 |
| 20,000 area/line, 100 | intersects | 2 | 10.7 | 1.9 | 21.9 | 2.0 | 2.04 |
| 20,000 area/line, 100 | intersects | 8 | 3.19 | 6.5 | 5.88 | 7.4 | 1.84 |
| 20,000 area/line, 100 | intersects | 48 | 1.93 | 10.8 | 2.15 | 20.3 | 1.11 |
| 20,000 area/line, 100 | intersects | 96 | 1.98 | 10.5 | 3.11 | 14.0 | 1.57 |
| 20,000 area/line, 100 | relate | 1 | 87.2 | 1.0 | 181 | 1.0 | 2.07 |
| 20,000 area/line, 100 | relate | 2 | 44 | 2.0 | 91.3 | 2.0 | 2.07 |
| 20,000 area/line, 100 | relate | 8 | 11.8 | 7.4 | 23.6 | 7.6 | 2.01 |
| 20,000 area/line, 100 | relate | 48 | 3.68 | 23.7 | 5.12 | 35.3 | 1.39 |
| 20,000 area/line, 100 | relate | 96 | 3.71 | 23.5 | 5.27 | 34.3 | 1.42 |
| 2,000 area/area, 1,000 | intersects | 1 | 16.8 | 1.0 | 27.7 | 1.0 | 1.65 |
| 2,000 area/area, 1,000 | intersects | 2 | 8.57 | 2.0 | 14.2 | 2.0 | 1.66 |
| 2,000 area/area, 1,000 | intersects | 8 | 2.56 | 6.6 | 3.89 | 7.1 | 1.52 |
| 2,000 area/area, 1,000 | intersects | 48 | 1.85 | 9.1 | 1.84 | 15.1 | 0.99 |
| 2,000 area/area, 1,000 | intersects | 96 | 1.83 | 9.2 | 2.85 | 9.7 | 1.56 |
| 2,000 area/area, 1,000 | relate | 1 | 40.4 | 1.0 | 57.2 | 1.0 | 1.41 |
| 2,000 area/area, 1,000 | relate | 2 | 20.3 | 2.0 | 28.9 | 2.0 | 1.42 |
| 2,000 area/area, 1,000 | relate | 8 | 5.55 | 7.3 | 7.85 | 7.3 | 1.41 |
| 2,000 area/area, 1,000 | relate | 48 | 2.86 | 14.1 | 2.53 | 22.6 | 0.88 |
| 2,000 area/area, 1,000 | relate | 96 | 2.73 | 14.8 | 3.37 | 17.0 | 1.23 |
| 5,000 area/line, 10 to 10,000 | intersects | 1 | 7.47 | 1.0 | 13.3 | 1.0 | 1.77 |
| 5,000 area/line, 10 to 10,000 | intersects | 2 | 3.92 | 1.9 | 7.68 | 1.7 | 1.96 |
| 5,000 area/line, 10 to 10,000 | intersects | 8 | 1.45 | 5.1 | 2.52 | 5.3 | 1.73 |
| 5,000 area/line, 10 to 10,000 | intersects | 48 | 1.67 | 4.5 | 1.58 | 8.4 | 0.95 |
| 5,000 area/line, 10 to 10,000 | intersects | 96 | 1.67 | 4.5 | 2.68 | 4.9 | 1.61 |
| 5,000 area/line, 10 to 10,000 | relate | 1 | 27.4 | 1.0 | 88 | 1.0 | 3.21 |
| 5,000 area/line, 10 to 10,000 | relate | 2 | 15.2 | 1.8 | 55.5 | 1.6 | 3.65 |
| 5,000 area/line, 10 to 10,000 | relate | 8 | 4.95 | 5.5 | 16.5 | 5.3 | 3.34 |
| 5,000 area/line, 10 to 10,000 | relate | 48 | 2.53 | 10.8 | 5.8 | 15.2 | 2.30 |
| 5,000 area/line, 10 to 10,000 | relate | 96 | 2.6 | 10.5 | 5.37 | 16.4 | 2.06 |

Load after: 3.13.
