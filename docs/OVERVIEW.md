# rattle-geo: an overview

rattle-geo is a software library for geometry in the plane. It answers this question: **how do two geometries relate?** For example: is this well in this zone?

The library also repairs geometries that are not valid.

## Terms

| Term | Meaning |
|---|---|
| Geometry | A point, a line, a polygon or a collection of these |
| Predicate | A question about two geometries. The answer is true or false. |
| Matrix | Nine symbols that show how the inside, the border and the outside of two geometries meet |
| Valid | The geometry obeys the rules of the OGC, the standards group for map data |
| GEOS | The C++ library that many map tools use for these questions |
| Rattle | A language similar to Rust. Its compiler checks proofs about the code. |

## What the library does

The library has the ten OGC predicates: `intersects`, `disjoint`, `equals`, `touches`, `crosses`, `within`, `contains`, `overlaps`, `covers` and `coveredBy`. It also gives the matrix.

<img src="images/predicates.svg" width="600" alt="Four pairs of polygons. In each pair, B is within, touches, overlaps or is disjoint from A.">

*Figure 1. Four of the ten predicates.*

## Why the project exists

A small error in geometry code can give a wrong answer or stop a program. rattle-geo uses two different checks against this.

<img src="images/two-checks.svg" width="600" alt="The source goes to the build, which checks the proofs, and to the parity tests, which compare the answers with GEOS.">

*Figure 2. The two checks.*

1. **Proofs.** The build proves that the library has no undefined behavior and never panics. A panic is a stop of the program because of a fault. The build also proves that each call ends. The crate `batch` does not have this last proof.
2. **Parity tests.** These tests compare each answer with the answer of GEOS 3.15.1.

The proofs do not show that the answers are equal to those of GEOS. Only the tests show that. The library does not contain or link GEOS.

## How it works

<img src="images/data-flow.svg" width="600" alt="Coordinates go to a Builder, which makes a Geom. The Geom goes to relate, or first to repair. relate gives the answer.">

*Figure 3. The data flow.*

1. Your program gives coordinates to a `Builder`.
2. The `Builder` checks the structure and makes a `Geom`. A `Geom` is a geometry in memory.
3. `relate` compares two `Geom` values and gives the answer.

`relate` first does quick checks, such as a comparison of the bounding boxes. If a quick check gives the answer, the slow steps do not run.

A crate is one unit of code. These are the crates that you use directly:

| Crate | Function |
|---|---|
| `geometry` | Makes a `Geom` from coordinates |
| `relate` | Answers predicates and gives the matrix |
| `repair` | Examines if a geometry is valid, and repairs it |
| `batch` | Asks one question about many pairs, on many threads |

## Repair

A predicate accepts a geometry that is not valid, but the answer can be a surprise. Repair the geometry first.

<img src="images/repair.svg" width="600" alt="Before the repair, the hole of a polygon goes out of its shell. After the repair, there are two valid polygons.">

*Figure 4. The point (5, 2) is within the geometry only after the repair.*

`repair` uses the `linework` rule of GEOS. For some geometries, `repair` returns an error, and GEOS can have a result. In the tests, this occurred for 18% of the random geometries. The tests use many difficult geometries, so this number does not apply to map data.

## Use from a chat

The folder `server/` has an MCP server. An MCP server gives tools to a chat, such as Claude Code.

- GEOS makes geometries: buffer, cut, split and dissolve.
- rattle-geo repairs geometries and answers questions about them.

The server runs on any computer. rattle-geo runs on a machine with x86-64 Linux, and the server connects to it. The [server README](../server/README.md) has the setup steps.

## Results

These are the results of a full test run on 2026-12-21:

| Check | Cases | Different from GEOS |
|---|---|---|
| Random pairs | 1,860,000 | 0 |
| Fixed pairs | 4,772 | 0 |
| Repair | 129,544 | 0, but 18% returned an error |

The next table shows the median time of one call, in microseconds. The tests used one core of an Intel Xeon Platinum 8559C. Each polygon has 1,000 vertices.

| Question | rattle-geo (µs) | GEOS (µs) |
|---|---|---|
| Polygon intersects polygon | 4.68 | 9.82 |
| Matrix of two polygons | 21.1 | 29.5 |
| Polygon intersects point | 0.21 | 1.02 |

GEOS is faster in some cases. One example is two lines that cross at almost each vertex.

## Try it

You must have a machine with x86-64 Linux and AVX2. The library does not run on ARM or macOS. You must also have the Rattle compiler. The [README](../README.md) has the installation steps.

1. Open a terminal in the root of the repository.
2. Build the library and check the proofs.
   ```
   bazel build //...
   ```
3. Run the smallest example.
   ```
   bazel run //examples/square
   ```

The last line of the output is `all good`.

## Limits

- The plane is flat. The library uses longitude and latitude as x and y.
- The library uses only x and y. It does not use height.
- The library does not make buffers or measure distances. In the MCP server, GEOS makes the buffers.
- The library copies the known wrong answers of GEOS. [parity/known.md](../parity/known.md) has the list.
- Rattle is a research preview. Use this library as an experiment.

## Read more

| Document | Content |
|---|---|
| [GUIDE.md](GUIDE.md) | How to use the library in your program |
| [index.html](index.html) | The full reference |
| [PLAN.md](../PLAN.md) | The design and the decisions |
| [results/](../results) | The measured results |

*Last updated: 2026-12-21*
