# Final check

2026-12-20 (UTC) on the benchmark machine, from a clean clone. The machine and the method of the benchmark are those of [phase 9](phase9.md).

- `bazel build //...`: passes, with no axioms. No crate skips its proofs or lists a module as unproved.
- `bazel test //...`: 8 of 8 pass. `parity/run.sh --self-test`: passes.
- `parity/run.sh --suite`: 4,755 cases, 0 mismatches, 4 explained results.
- `parity/run.sh --fuzz 10000000 --seed 99`: 10,000,000 cases, 0 mismatches, 5,028 explained results. [known.md](../parity/known.md) has the causes.
- `parity/run.sh --batch 3000 --seed 99`: the same bytes on 1, 2, 3, 8 and 96 threads.

In the table, plain calls are faster than GEOS in each row, by 1.27 times or more. Prepared calls are slower in five of 48: four with 10
vertices (0.94 to 0.98), and `covers` for areas with 1,000 (0.96). Not in the table: lines that cross at almost each vertex, where GEOS is
faster. See [phase 12](phase12.md).

Load before: 0.03. Microseconds for a call, and how many times faster Rattle is.

| Pair | Vertices | Question | Rattle | GEOS | Ratio | Rattle, prepared | GEOS, prepared | Ratio |
|---|--:|---|--:|--:|--:|--:|--:|--:|
| area/area | 10 | intersects | 0.565 | 1.41 | 2.49 | 0.451 | 0.813 | 1.80 |
| area/area | 10 | covers | 0.174 | 0.401 | 2.30 | 0.164 | 0.219 | 1.33 |
| area/area | 10 | relate | 1.53 | 4.02 | 2.63 | 1.3 | 3.51 | 2.71 |
| area/area | 100 | intersects | 0.918 | 2.28 | 2.48 | 0.732 | 2.19 | 2.99 |
| area/area | 100 | covers | 0.318 | 0.631 | 1.99 | 0.341 | 0.437 | 1.28 |
| area/area | 100 | relate | 3.77 | 8.05 | 2.13 | 3.36 | 7.06 | 2.10 |
| area/area | 1,000 | intersects | 4.68 | 9.82 | 2.10 | 4.41 | 9.96 | 2.26 |
| area/area | 1,000 | covers | 1.24 | 1.97 | 1.59 | 2.11 | 2.03 | 0.96 |
| area/area | 1,000 | relate | 21.1 | 29.5 | 1.40 | 17.5 | 25.7 | 1.47 |
| area/area | 10,000 | intersects | 115 | 146 | 1.27 | 89.6 | 156 | 1.74 |
| area/area | 10,000 | covers | 15.8 | 22.8 | 1.44 | 33.4 | 61.6 | 1.84 |
| area/area | 10,000 | relate | 201 | 318 | 1.59 | 170 | 239 | 1.40 |
| area/line | 10 | intersects | 0.339 | 0.705 | 2.08 | 0.281 | 0.298 | 1.06 |
| area/line | 10 | covers | 0.129 | 0.271 | 2.10 | 0.127 | 0.122 | 0.96 |
| area/line | 10 | relate | 1.16 | 2.37 | 2.05 | 1.01 | 2.28 | 2.24 |
| area/line | 100 | intersects | 0.562 | 1.44 | 2.57 | 0.51 | 1.33 | 2.61 |
| area/line | 100 | covers | 0.348 | 1.25 | 3.58 | 0.385 | 0.456 | 1.19 |
| area/line | 100 | relate | 3.65 | 9.04 | 2.48 | 3.63 | 9.03 | 2.48 |
| area/line | 1,000 | intersects | 3.18 | 7.7 | 2.42 | 3.67 | 10.4 | 2.83 |
| area/line | 1,000 | covers | 2.27 | 18.4 | 8.07 | 3.78 | 5.86 | 1.55 |
| area/line | 1,000 | relate | 12.7 | 42.7 | 3.36 | 13.7 | 45.1 | 3.30 |
| area/line | 10,000 | intersects | 39.8 | 59.8 | 1.50 | 58.9 | 108 | 1.84 |
| area/line | 10,000 | covers | 102 | 517 | 5.05 | 127 | 164 | 1.29 |
| area/line | 10,000 | relate | 141 | 708 | 5.00 | 166 | 729 | 4.40 |
| line/line | 10 | intersects | 0.293 | 0.456 | 1.56 | 0.223 | 0.218 | 0.98 |
| line/line | 10 | covers | 0.0437 | 0.136 | 3.10 | 0.0358 | 0.0948 | 2.64 |
| line/line | 10 | relate | 0.652 | 1.54 | 2.35 | 0.558 | 1.38 | 2.47 |
| line/line | 100 | intersects | 0.762 | 1.32 | 1.74 | 0.599 | 0.677 | 1.13 |
| line/line | 100 | covers | 0.039 | 0.119 | 3.05 | 0.0299 | 0.0808 | 2.70 |
| line/line | 100 | relate | 1.6 | 4.99 | 3.11 | 1.53 | 4.82 | 3.14 |
| line/line | 1,000 | intersects | 1.03 | 1.62 | 1.57 | 1.11 | 1.58 | 1.42 |
| line/line | 1,000 | covers | 0.0646 | 0.342 | 5.30 | 0.101 | 0.299 | 2.98 |
| line/line | 1,000 | relate | 2.96 | 14.4 | 4.88 | 3.36 | 14.3 | 4.26 |
| line/line | 10,000 | intersects | 4.15 | 6.18 | 1.49 | 13.8 | 14.3 | 1.04 |
| line/line | 10,000 | covers | 0.0312 | 0.098 | 3.14 | 0.025 | 0.0549 | 2.19 |
| line/line | 10,000 | relate | 4.9 | 66 | 13.46 | 15 | 65.9 | 4.38 |
| area/point | 10 | intersects | 0.111 | 0.232 | 2.09 | 0.0991 | 0.093 | 0.94 |
| area/point | 10 | covers | 0.113 | 0.286 | 2.54 | 0.101 | 0.0968 | 0.96 |
| area/point | 10 | relate | 0.175 | 0.53 | 3.03 | 0.14 | 0.451 | 3.22 |
| area/point | 100 | intersects | 0.133 | 0.402 | 3.02 | 0.128 | 0.248 | 1.95 |
| area/point | 100 | covers | 0.134 | 0.459 | 3.43 | 0.13 | 0.255 | 1.96 |
| area/point | 100 | relate | 0.195 | 0.702 | 3.60 | 0.166 | 0.61 | 3.66 |
| area/point | 1,000 | intersects | 0.21 | 1.02 | 4.87 | 0.238 | 1.83 | 7.68 |
| area/point | 1,000 | covers | 0.213 | 1.08 | 5.06 | 0.241 | 1.84 | 7.66 |
| area/point | 1,000 | relate | 0.305 | 1.4 | 4.58 | 0.309 | 2.52 | 8.16 |
| area/point | 10,000 | intersects | 2.01 | 12.9 | 6.40 | 1.75 | 50 | 28.57 |
| area/point | 10,000 | covers | 2.02 | 12.9 | 6.39 | 1.75 | 50.1 | 28.58 |
| area/point | 10,000 | relate | 2.13 | 13.2 | 6.20 | 1.8 | 47.5 | 26.34 |

Load after: 0.76.
