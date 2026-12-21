# Repair and validity (2026-12-20)

`repair/` has `is_valid` (GEOSisValid) and `repair` (GEOSMakeValid with the linework rule). It is total code: the
build proves that it ends and never panics.

## Against GEOS 3.15.1

| Check | Shapes | Equal | Both fail | Unread | Refused | Mismatch |
|---|---|---|---|---|---|---|
| `--repair 20000 --seed 2` | 129,544 | 104,725 | 17 | 1,303 | 23,499 | 0 |
| `--repair 20000 --seed 3` | 129,544 | 104,654 | 19 | 1,347 | 23,524 | 0 |

"Refused" is an error of ours where GEOS may have an answer: NaN or infinity, coordinates below 1e-100 or above
1e100, or shapes where GEOS may snap. About 18% of these random shapes are refused, since they aim at such cases.
"Equal" has the valid shapes too, which come back unchanged. [known.md](../parity/known.md) has the reasons.

## Times

On the benchmark machine, one core, the median of 10 passes. The shapes are random, tangled, and all repaired by both; the checksums
agree. Real map data wasn't timed.

| Points | Shapes | Rattle | GEOS | GEOS / Rattle |
|---|---|---|---|---|
| 3 to 21 | 200 | 18.5 us | 183 us | 9.9 |
| 21 to 116 | 80 | 111 us | 2,530 us | 23 |
| 120 to 813 | 10 | 983 us | 25,688 us | 26 |

`cli bench-repair` and `oracle bench-repair` make these numbers from a file of cases.
