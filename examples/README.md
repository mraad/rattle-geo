# Examples

Set up Rattle first, as in the [main README](../README.md#setup). Then:

```
bazel run //examples/predicates        # one of them
examples/run.sh                        # all that need no data, compared with expected.txt
./on.sh HOST examples/run.sh           # the same from a Mac, on an x86-64 Linux machine
```

| Example | What it shows |
|---|---|
| [contracts](contracts/src/main.rt) | Rattle alone: `requires`, `ensures`, `#[total]`, a [spec](contracts/specs/Lib.antt) and a [loop invariant](contracts/proofs/Invariants.antt) |
| [square](square/src/main.rs) | The smallest one: a `Builder`, and `within` against `covered by` for a point on the border |
| [repaired](repaired/src/main.rs) | `repair` before a question: a hole that reaches out of its shell, and `within` before and after |
| [predicates](predicates/src/main.rs) | The ten predicates, the matrix, a pattern, and an error for a bad shape |
| [points](points/src/main.rs) | Many points in a few polygons, with `Prepared`. Also `contains` against `covers` |
| [many_pairs](many_pairs/src/main.rs) | One question about many pairs on up to 8 threads, with `batch` |
| [point_in_polygon](point_in_polygon/src/main.rs) | Points in many polygons, read from WKB, with a tree of boxes. It needs data: see [the guide](../docs/GUIDE.md#6-example-which-time-zone-is-each-point-in) |
| [proved](proved/src/main.rt) | Both together: a function on geometries that is proved to end and never panic |

`shapes/` is their shared helper. It makes shapes from lists of coordinates or from WKB, since the library reads no format.

Files in `.rs` are in Rattle's Rust dialect: you write Rust, and the build proves that there is no undefined behavior, though a
panic is possible. Files in `.rt` are plain Rattle, where each index and each sum needs a proof too. Most of those are found
without help.

## Break a proof

The quickest way to see what a build checks is to break something in `contracts/src/main.rt`, and to run
`bazel build //examples/contracts`. Each of these fails, and names the function:

- In `count`, add 2 for each mark instead of 1. The result isn't the count any more.
- In `share`, take `0 < whole` out of the `requires`. The division could be by zero.
- In `main`, call `share(found, 0)`. The caller has to prove the `requires`, and can't.
