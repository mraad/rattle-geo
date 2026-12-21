# PLAN: OGC spatial predicates in Rattle, with GEOS parity

Status: approved on 2026-12-19. Section 6 tracks progress.

## Context

The original task asks for the OGC predicates in Zen C, in a separate project, zenc-geo. This plan does the same work in [Rattle](https://github.com/anthropics/rattle), Anthropic's Rust-like language with machine-checked proofs (released 2026-12-17).

The goal, scope, GEOS reference and parity rules stay the same. The language findings, architecture, tooling and phases are new.

Decided: safety proofs plus functional proofs of key parts, in a new repo, `rattle-geo`.

## 1. Summary and recommended approach

- **Scope:** equals, disjoint, intersects, touches, crosses, within, contains, overlaps, covers, coveredBy, `relate`, `relate` with a pattern. All 2D types, GeometryCollection and empties.
- **Reference:** GEOS **3.15.1**, commit `355bdf141fbe22ba87d80c8324fc23213bfe7bcd`. The latest stable release on 2026-12-19.
- **Engine:** one small relate engine that follows the *decision rules* of RelateNG, with our own data layout:
  1. Settle cheap cases: dimensions, envelopes, points.
  2. Find edge intersections. Store each as a flat record ("node section").
  3. Sort the records by point. Evaluate each group of equal points as one node.
  4. Raise cells in a 3×3 matrix. Stop when the predicate is decided.
- **What Rattle adds:** a proof that the result does not depend on the order of matrix updates. That claim is what makes index, SIMD and threads safe to add. In Zen C it can only be tested.
- **What proofs do not cover:** that our answers equal GEOS. Only the parity tests show that.
- **Arithmetic must be the same as GEOS, not better.** GEOS falls back to double-double, which is not exact. An exact test would give other answers on near-degenerate input.

## 2. Rattle findings

Pinned at commit `3237c1496bb7566637d2bacf51c67d8c984d4e56`, the only commit. Rattle is a research preview: not maintained, no security audit, known holes.

**Phase 1 settled every probe on 2026-12-19.** The last column has the result. `probes/` held the code until 2026-12-20. Since then `gate.sh` checks the real program instead, with `--primitives` and a search for fused operations.

| Feature | Use here | Status |
|---|---|---|
| Contracts, `#[total]`, proofs on every build ([guide](https://github.com/anthropics/rattle/blob/main/rattle/docs/GUIDE.md)) | No undefined behavior, no panic, termination | **Yes.** Two loops and a sort are proved against specs: 2 loop invariants, 1 measure, no handwritten goal, 1 run. Five planted bugs are all refused. These loops are small, so they say little about `node` and `engine` |
| Rust dialect, per module | First version of the large modules: safe, may panic | **Yes.** A `.rs` program calls a total library. A crate whose root is `.rs` is unconfined, so `relate` needs an `.rt` root before its first plain module |
| `MaybeNan<f64>` | All coordinates and robust arithmetic | **Yes.** Double-double code is total with no handwritten proof |
| No automatic fused multiply-add | Bit parity with GEOS | **Yes, none.** 10 million cases equal C built with `-ffp-contract=off`, in normal and `o3` builds. The disassembly has 32 products and no fused operation |
| `Simd<f64, N>`, `Mask`, `load_or`, `load_select` | Filters on several segments | **Arithmetic: yes.** Four lanes equal scalar code. `load_or` and `load_select` weren't needed |
| `thread::scope` | Batch calls | **Yes.** 1, 3 and 8 threads give the same bytes. It is `#[partial]`, so **threaded calls cannot be proved to terminate** |
| Sorting with our own order | Node records | **Yes, derived.** `#[derive(Ord)]` on integer keys has its laws proved for free. Equal points only have to be neighbors, so no handwritten float order is needed |
| `#[test]`, `rattle_test` | Unit tests | [Docs](https://github.com/anthropics/rattle/blob/main/rattle/tests/runner/README.md). Tests are proved safe too |
| `const fn`, `const_eval = True` | Optional rule table | Docs. Not planned |
| Calling C | **Not used** | [Docs](https://github.com/anthropics/rattle/blob/main/rattle/compiler/backend/abi/ffi/README.md): each import becomes an axiom, and one false axiom voids every guarantee |
| Memory | `Vec`, owners and borrows; no raw pointers | Docs: raw pointers need handwritten separation-logic proofs |

**Limits that shape the plan**
- Only x86-64 Linux. No Mac and no ARM, so no arm64 parity check.
- A verified program can still run out of stack or heap.
- The [threat model](https://github.com/anthropics/rattle/blob/main/rattle/docs/THREAT_MODEL.md) lists front-end bugs that silently miscompile some programs. Their test generator made no floats and no threads. Parity tests therefore stay essential for proved code.
- A panic ends the process with `SIGILL`, and a stack overflow with `SIGTRAP`.

## 3. Literature review

Reused from zenc-geo `PLAN.md` section 3, which records how deeply each source was read. Only the last column is new. The full source table is copied into the repo's `PLAN.md`.

**Main sources:** [RelateNG source](https://github.com/libgeos/geos/blob/3.15.1/src/operation/relateng/RelateNG.cpp), [orientation source](https://github.com/libgeos/geos/blob/3.15.1/src/algorithm/CGAlgorithmsDD.cpp), [Davis 2024](https://lin-ear-th-inking.blogspot.com/2024/05/jts-topological-relationships-next.html), [Clementini et al. 1993](https://doi.org/10.1007/3-540-56869-7_16), [Shewchuk 1997](https://doi.org/10.1007/PL00009321), [Ozaki et al. 2016](https://doi.org/10.1007/s10543-015-0574-9), [Bartels et al. 2023](https://arxiv.org/abs/2208.00497), [Hormann & Agathos 2001](https://doi.org/10.1016/S0925-7721(01)00012-8), [STR packing 1997](https://ieeexplore.ieee.org/document/582015), [SIMD R-tree 2023](https://arxiv.org/abs/2309.16913), [Topology Joins 2026](https://openproceedings.org/2026/conf/edbt/paper-19.pdf), [RayJoin 2024](https://par.nsf.gov/servlets/purl/10514505).

n = vertices, k = intersections.

| Candidate | Time | Robustness | Parallel | Simplicity | Fit with Rattle |
|---|---|---|---|---|---|
| Topology graph (old RelateOp) | O(n log n + k) | Fails on some invalid input | Poor | Low | Poor: linked objects fight ownership and proofs |
| **Point-local nodes (RelateNG rules)** | O(n log n + k log k) typical, O(n²) worst | **Same rules as GEOS** | **Good** | **Medium** | **Good: flat arrays, simple loop measures** |
| Plane sweep | O(n log n + k log n) | Needs a consistent order of rounded points | Poor | Low | Poor: hard invariants |
| Full overlay, then matrix | O(n log n + k) | Rounding moves edges | Medium | Low | Poor: large proof surface |
| Code per predicate and type pair | Best for single cases | Rules drift apart | Good | Low in total | Poor: the same proofs repeated |
| Raster filter, then exact | Linear in cells after setup | Needs an exact engine | Very good | Medium | Later, if ever |
| GPU ray tracing | Fast for big batches | Bit parity is hard | Excellent | Low | None: Rattle has no GPU target |

**Choice:** point-local nodes. It keeps GEOS's answers on invalid input, and it has the smallest proof surface.

**Open GEOS bugs in 3.15.1:** [#1594](https://github.com/libgeos/geos/issues/1594) (crash or wrong matrix), [#1596](https://github.com/libgeos/geos/issues/1596) (wrong `covers`), [#1627](https://github.com/libgeos/geos/issues/1627) (self-crossing line).

## 4. Architecture and design decisions

### 4.1 Layout of the repo

```
rattle-geo/
  MODULE.bazel  .bazelversion  .bazelrc     # Rattle's local path goes in a git-ignored user.bazelrc
  relate/       src/ specs/ proofs/         # the library: no IO, no foreign code
  robust/       src/ proofs/                # its floating-point arithmetic, total
  rules/        src/ specs/ proofs/         # its matrix and predicate rules, total
  cli/          src/main.rt                 # reads cases, writes results
  bench/        src/main.rt                 # o3 = True
  parity/       oracle.c  primitives.cpp  xml2cases.py  parity.py  run.sh  known.md  cases/
  on.sh                                     # sync to a machine and run one command there
```

Modules of `relate`: `geom`, `envelope`, `locate`, `edges`, `node`, `engine`; later `index`, `simd`, `batch`.

### 4.2 One engine with early exit
One engine serves all predicates. A predicate is a small rule: which steps run, a "decided yet?" test, and a final matrix test. Fast paths are allowed only where the answer is the same: dimension, envelope, point sets, and the GEOS rectangle shortcut.

### 4.3 Geometry layout
One read-only `Geom`:
- `xs`, `ys`: all coordinates, apart, so one vector load gives several vertices.
- `rings`: first vertex, count, envelope, role.
- `elems`: kind, parent, end, first ring, ring count, in document order.

The type invariant (a `ghost` field) says that every index range is in bounds. It is proved once at construction, and every later loop can use it. Threads share `&Geom` without locks.

### 4.4 Robustness
- Repeat the GEOS filter, double-double fallback, segment intersection and ring orientation, operation by operation.
- Use `MaybeNan<f64>` throughout. Plain `f64` operators demand a proof that no NaN appears. That is false for input we must accept: large coordinates overflow, and inf − inf is NaN.
- Return an error only where GEOS does, for example a non-finite third point in orientation.
- Never call `mul_add`.

### 4.5 Proof depth

| Part | Level |
|---|---|
| `robust`, `matrix`, `rules` | `#![total]` from the first commit |
| `geom`, `locate`, `edges`, `node`, `engine` | Rust dialect until serial parity is complete, then converted to `#![total]` |
| `index`, `simd` | `#![total]` before merge |
| `batch` | Never panics; cannot be total, because `thread::scope` is partial |
| `cli`, `bench` | Safe only; they do IO |

**Functional proofs**, each small and each behind a claim this plan relies on:
1. **Order does not matter:** raising matrix cells in any permutation of the same updates gives the same matrix.
2. **Early exit is safe:** once a predicate is decided, further raises do not change the answer.
3. **Patterns:** the matcher equals its spec for all valid patterns.
4. **Mod-2 rule:** the sort-and-count code equals "odd number of line ends at this point".

Proof 1 assumes the *same set* of updates. That index, SIMD and threads produce the same set is tested, not proved.

**Rule:** no `proved = False`, `unproved` modules or `axioms` in `relate`. A contract is never weakened to make a build pass.

### 4.6 Parallelism

| Level | Decision |
|---|---|
| Across a batch of pairs | **Yes.** Fixed blocks, one scratch per thread. Slot *i* depends only on pair *i* |
| SIMD inside a pair | **Yes**, for envelope, ray-crossing and orientation filters. Unsure lanes use scalar code |
| Threads inside a pair | **No.** Too little gain (Phase 12) |
| GPU | **No** |

Serial below 256 pairs or 100,000 vertices per batch. This is a first guess; Phase 11 replaces it with a measured value.

### 4.7 Public API

```rattle
pub enum Error { NonFinite, BadRing, BadPattern, .. }

impl Geom     { pub fn builder() -> GeomBuilder }              // finish() -> Result<Geom, Error>
pub fn relate(a: &Geom, b: &Geom, s: &mut Scratch) -> Result<Matrix, Error>
pub fn relate_pattern(a: &Geom, b: &Geom, p: &Pattern, s: &mut Scratch) -> Result<bool, Error>
pub fn test(op: Predicate, a: &Geom, b: &Geom, s: &mut Scratch) -> Result<bool, Error>
pub fn intersects(..)                                          // and nine more one-line wrappers
impl Prepared { pub fn new(a: &Geom) -> Prepared }             // Phase 9
pub fn batch(op, pairs: &[(u32, u32)], a: &[Geom], b: &[Geom], out: &mut [u8], threads: usize)  // Phase 11
```

Not included: WKT/WKB parsing, other boundary rules, a C API.

## 5. Parity strategy

**GEOS stays in its own process.** `oracle.c` is a C program that links `~/.local/geos-3.15.1`. It stops if `GEOSversion()` is not 3.15.1. This matters: a machine can also hold older `libgeos_c` copies inside Python wheels. The Rattle programs call no C, so their verdict must print **zero axioms**.

**Data flow**
```
XML, WKT, hand-written, seeded fuzz -> cases.bin -> oracle.c  -> geos.out   \
                                             \---> cli       -> rattle.out  -> parity.py
```
- `cases.bin` stores coordinates as raw 64-bit patterns. Text would lose bits, and WKB cannot tell `POINT EMPTY` from `POINT(NaN NaN)`.
- The format is defined in this repo. The design of zenc-geo's fuzzer is reused (small lattice, then a map to badly rounding coordinates), but not its uncommitted files.
- Cases run in blocks. If either program dies, its block reruns one case at a time, and that case becomes `CRASH`.

**Compared:** ten booleans, the 9-character matrix, pattern results and errors, for (A,B) and (B,A), against the **unprepared** GEOS calls.

| Source | Detail |
|---|---|
| GEOS XML suite at 3.15.1, and WKT in its `RelateNG*Test.cpp` | All relate, predicate, rectangle and invalid-input cases |
| JTS XML suite | Commit `2bedbab61d007fbeb0d61696fdc8cf50bf05edeb` |
| Hand-written | Every edge case in the task |
| Seeded fuzzing | Lattice contacts, shared edges, 1 to 4 units in the last place, map coordinates, 1e155 and 1e-170 scales, collections, NaN, infinity |

**Rules**
- The GEOS result is the judge. XML files supply inputs only.
- Five counts per run: match, mismatch, explained, unsupported, GEOS-disagrees-with-itself.
- **Unsupported** may only go down, and must be 0 after Phase 7.
- **Explained** needs an entry in `parity/known.md` with the cause and **a decision by the maintainer**.
- Every mismatch is reduced automatically and kept as a test case.
- Our own `CRASH` is always a failure, even where GEOS crashes too.

## 6. Phases

**Gate for every phase:** proofs check, all tests pass, zero unexplained mismatches, one `/code-review`. Then commit on a branch, push to the GitHub remote, open a PR and squash-merge. Never commit or push a failing phase.

**Machines:** one bootstraps and holds the benchmarks. Two others get a copy of the compiler and take proof builds, suites and long fuzz runs. An older processor runs the x86 check. Two machines run the same job only to compare their answers.

**Shared commands**, run through `./on.sh HOST '<command>'`:
```
bazel build //relate //cli              # checks every proof
bazel test //...                        # unit tests
parity/run.sh --suite                   # XML, WKT and hand-written cases
parity/run.sh --fuzz 200000 --seed 1    # seeded fuzzing
```
`bazel run //relate:relate.dev -- --only PREFIX` is for fast work only. It gives no verdict, so it never counts for the gate.

`on.sh` sends tracked and new files into a fresh folder, then swaps it into the same path. Deleted files cannot linger there. The threat model names stale files as a cause of false proofs.

### [x] Setup: toolchain (no repo code)
- Install rustup and Bazelisk at user level.
- Clone Rattle at the pinned commit to the root disk. Run `rustup target add x86_64-unknown-linux-musl` in `antt/`, then `./bootstrap.sh` in `rattle/`, as a tmux job that logs to a file. Rattle's docs give 4 to 6 hours on 12 cores.
- Keep `build/rattle` on the root disk, with its checksum. Put Bazel's output on NVMe, which is fast but wiped when the instance stops.
- **Exit:** the `cat` example builds with its proof and runs; its verdict prints no axiom. The tmux session is gone.
- **Fallback:** bootstrap fails → read the log and Rattle's open issues, then report.

### [x] Phase 1: parity harness and probes
- **Goal:** trust the test system, and settle every "Probe" in section 2, before any predicate exists.
- **Files:** `PLAN.md`, `README.md`, `LICENSE`, Bazel files, `on.sh`, all of `parity/`, `relate/src/{lib,geom}.rt`, `cli/`, `probes/`.
- **Algorithm:** section 5. `xml2cases.py` and `parity.py` use only Python's standard library.
- **Tests:** `parity/run.sh --self-test`; `bazel build //probes/...`; `probes/run.sh`.
- **Exit:**
  - GEOS against GEOS gives 0 mismatches. A planted error and a planted panic are both caught. The same seed gives the same bytes.
  - `two_sum`, `two_prod` and a double-double determinant match C built with `-ffp-contract=off`, bit for bit. The `o3` disassembly has no `vfmadd`, `vfmsub` or `vfnmadd`.
  - One total loop over a slice and one struct sort are proved. The number of proof lines and runs is recorded, to size Phase 8.
- **Risk → fallback:** fusion appears → stop and ask; parity would need another route. A lawful `Ord` is too costly → sort integer keys.
- **Commit:** `Add the GEOS parity harness and Rattle probes`

### [x] Phase 2: robust arithmetic
- **Goal:** orientation, segment intersection, ring direction. Point on segment moves to Phase 4, which is its first use.
- **Files:** `robust/`, `parity/primitives.cpp`, `cli/`. It is a crate of its own, since `#![total]` holds for a whole crate.
- **Algorithm:** Ozaki filter plus double-double, from [CGAlgorithmsDD](https://github.com/libgeos/geos/blob/3.15.1/src/algorithm/CGAlgorithmsDD.cpp); [LineIntersector](https://github.com/libgeos/geos/blob/3.15.1/include/geos/algorithm/LineIntersector.h).
- **Tests:** `parity/run.sh --primitives 100000000 --seed 1`.
- **Exit:** 10 million near-degenerate inputs agree bit for bit with GEOS's C++ `Orientation` and `LineIntersector`, in normal and `o3` builds. The C API hides the kind of crossing and the second point. The crate is total.
- **Result:** 0 mismatches in 200 million cases with `o3` and 100 million without. Nine planted faults are all found. The proofs needed one loop invariant and no handwritten goal.
- **Risk → fallback:** a bit differs → compare step by step with a C copy of the routine.
- **Commit:** `Add robust orientation and segment intersection`

### [x] Phase 3: matrix, rules, points and empties
- **Goal:** every predicate, `relate` and patterns for Point, MultiPoint and all empties. Functional proofs 1 to 3.
- **Files:** `rules/` (a total crate, with the specs and proofs), `relate/src/{engine,envelope,geom}.rs`.
- **Algorithm:** [RelatePredicate rules](https://github.com/libgeos/geos/blob/3.15.1/include/geos/operation/relateng/RelatePredicate.h); sorted point sets.
- **Tests:** `parity/run.sh --suite`; `parity/run.sh --fuzz 10000000 --seed 3`, also with `--nonfinite`.
- **Result:** 0 mismatches in 20 million cases. All finite cases with only points, or with an empty side, have an answer. Points with a NaN are unsupported until Phase 7: GEOS puts them in a `std::set`, whose answer then depends on its tree.
- **Exit:** 0 unexplained. Proofs 1 to 3 check. Bad patterns and rings give an error exactly where GEOS does.
- **Risk → fallback:** proof 2 is false for some rule → that rule gets no early exit, and the case is recorded.
- **Commit:** `Add predicate rules, points and empty geometries`

### [x] Phase 4: points against lines and polygons
- **Goal:** point location with holes and the mod-2 rule. Functional proof 4.
- **Files:** `relate/src/{locate,rectangle,engine}.rs`, `robust/` (point on segment, point in ring), `rules/` (the mod-2 rule and proof 4).
- **Algorithm:** [RayCrossingCounter](https://github.com/libgeos/geos/blob/3.15.1/src/algorithm/RayCrossingCounter.cpp); sorted line ends.
- **Tests:** `parity/run.sh --suite`; `parity/run.sh --fuzz 10000000 --seed 40`, also with `--nonfinite`.
- **Result:** 0 mismatches in 20 million cases. The rectangle shortcut for `intersects` came here from Phase 9, since GEOS also takes it for some spikes. Unsupported until Phase 7: non-finite input, and points where polygons of one collection touch.
- **Exit:** 0 unexplained in both argument orders. Proof 4 checks.
- **Risk → fallback:** zero-length lines differ → follow `getDimensionReal` in RelateGeometry.
- **Commit:** `Add point location in lines and polygons`

### [x] Phase 5: lines against lines
- **Goal:** node sections, sorting, node evaluation, self-noding.
- **Files:** `relate/src/{edges,node,sort,engine}.rs`, `robust/` (comparing angles).
- **Algorithm:** [RelateNode](https://github.com/libgeos/geos/blob/3.15.1/src/operation/relateng/RelateNode.cpp), [TopologyComputer](https://github.com/libgeos/geos/blob/3.15.1/src/operation/relateng/TopologyComputer.cpp). All segment pairs with an envelope test; no index.
- **Tests:** `parity/run.sh --suite`; `parity/run.sh --fuzz 10000000 --seed 50`, also with `--nonfinite`.
- **Result:** 0 mismatches in 20 million cases, and all finite cases with only lines have an answer. Comparing the pairs of A and B in reverse gives the same results. The pairs within one geometry can't be reordered: if products overflow, their order decides. Phases 9 to 11 have to keep it.
- **Exit:** 0 unexplained. Pairs of A and B in another order give identical output.
- **Risk → fallback:** node keys differ by rounding → return to the Phase 2 bit tests for that input.
- **Commit:** `Add line topology with node evaluation`

### [x] Phase 6: polygons
- **Goal:** L/A and A/A with holes, MultiPolygons and shared edges.
- **Files:** `relate/src/{node,edges,locate,sort,engine}.rs`, `robust/` (crossing at a node).
- **Algorithm:** [PolygonNodeConverter](https://github.com/libgeos/geos/blob/3.15.1/src/operation/relateng/PolygonNodeConverter.cpp).
- **Tests:** `parity/run.sh --suite`; `parity/run.sh --fuzz 10000000 --seed 60`, also with `--nonfinite`.
- **Result:** 0 mismatches in 20 million cases. Still unsupported: points where polygons of one collection touch (under 1 % of finite results), and most non-finite input. Both belong to Phase 7.
- **Exit:** 0 unexplained, valid and invalid input.
- **Risk → fallback:** GEOS sorts tied corners with an unstable sort → record those cases and ask the maintainer.
- **Commit:** `Add polygon topology`

### [x] Phase 7: collections, non-finite input, full serial parity
- **Goal:** complete and correct serial version.
- **Files:** `relate/src/{index,points}.rs` (new), `relate/src/{engine,edges,node,locate}.rs`, `rules/` (when a pattern is settled).
- **Algorithm:** [RelatePointLocator](https://github.com/libgeos/geos/blob/3.15.1/src/operation/relateng/RelatePointLocator.cpp), [AdjacentEdgeLocator](https://github.com/libgeos/geos/blob/3.15.1/src/operation/relateng/AdjacentEdgeLocator.cpp).
- **Tests:** `parity/run.sh --suite`; `parity/run.sh --fuzz 10000000 --seed 70` and `--seed 71`, also with `--nonfinite`.
- **Result:** 0 mismatches and 0 unsupported in 40 million cases. GEOS fails at the first infinite coordinate it tests, but stops once the answer is settled. So the engine now goes through edges in the order of GEOS, with the same tree of boxes. Phase 9 can build on that tree, but has to keep its order.
- **Exit:** unsupported 0, unexplained 0, crashes 0. The CLI verdict prints zero axioms.
- **Risk → fallback:** GEOS bugs appear here → question 1 in section 7.
- **Commit:** `Complete GEOS parity for all geometry types`

### [x] Phase 9: index and prepared geometry
It came before Phase 8, so that the proofs are about code that doesn't change any more.
- **Goal:** index the edges; reuse the index across calls.
- **Files:** `relate/src/{index,edges,locate,engine,geom}.rs`, `robust/`, `cli/src/bench.rs`, `bench/`, `parity/`, `results/`.
- **Algorithm:** boxes of rings and members are kept. Pairs of A and B come first, then other edges near them, from a static packed tree (STR). Prepared geometries keep that tree, and a tree of boxes over each ring for point location.
- **Order:** it only matters for input that isn't finite, or if products overflow or underflow. The first goes through the edges in the order of GEOS. The second is found by trying a pair of segments both ways, and then also does.
- **Tests:** full suite; `parity/run.sh --fuzz 1000000 --seed 91`, also with `--nonfinite` and `--dense`. Each call is also made with a prepared A, and has to give the same.
- **Result:** 0 mismatches in 6.1 million cases and the suite, which now also has the 14 cases that were too large before. Plain calls are faster than GEOS in all rows but one, a tie. Prepared calls miss the target in 8 of 48 rows, by up to 16%: see [results/phase9.md](results/phase9.md). Eleven of twelve planted faults are found. The twelfth showed a check that did nothing, which is gone. Two faults needed more than the normal fuzz cases: so there are `--dense` cases, and 17 new fixed ones.
- **Exit:** parity unchanged. Benchmark published against unprepared **and** prepared GEOS at 10, 100, 1,000 and 10,000 vertices. Target: no slower than GEOS; a miss is reported. That `index` and `edges` are total moved to Phase 8.
- **Risk → fallback:** small inputs get slower → use the index only above a measured size. Not needed: plain calls with 10 vertices are 1.3 to 2.8 times as fast as GEOS.
- **Commit:** `Add an edge index and prepared geometry`

### [x] Phase 8: prove the serial engine total
- **Goal:** `geom`, `locate`, `index`, `edges`, `node` and `engine` cannot panic and always end. One module per PR, in that order. `#![total]` holds for a whole crate, so `relate/` is split.
- **Files:** those modules, `proofs/`, `proofs/Invariants.antt`.
- **Done:** `geometry/` (the builder, boxes and point keys), with six handwritten goals and the invariant that all indexes are in range. `relate` reads its fields, since unproved code can't call a function with a `requires`.
- **Done:** `index/` (the sort, the box tree and the strips). Each tree level is proved smaller than the one below. A search only follows nodes that come before the current one, so no proof is needed that sorting keeps the items. Small box functions are `#[inline]`: without it, calls from another crate made plain calls with an index up to 20% slower.
- **Done:** `points`, now in `geometry/`. Each walk in its tree is limited to as many steps as there are nodes, so it needs no invariant. That its links stay a tree isn't proved: a unit test and the parity tests with a NaN check that.
- **Done:** `node/` (the sections at a point, and the places around it). If an edge of A or B were missing at a node, a place would stay unknown. That was a panic, and is now the error `Fault`.
- **Done:** `edges/`. Where no proof shows that an index is in range, the code checks it and returns the error `Fault`. The test program crashes on that error, so a parity test can't miss it.
- **Done:** `locate/`, in the same way.
- **Done:** `relate/` (`rectangle` and `engine`). Nothing had to stay in the Rust dialect.
- **Algorithm:** loop invariants from the `Geom` invariant; measures that count what is left.
- **Tests:** `bazel build //relate`; full suite; `--fuzz 10000000 --seed 8`.
- **Exit:** each converted module is `#![total]`, or is on the fallback list with its open goal. Parity output is byte-identical to Phase 7.
- **Risk → fallback:** a goal stays open → that module stays in the dialect, still proved free of undefined behavior, and `README.md` says so.
- **Commit:** `Prove <module> total`

### [x] Phase 10: SIMD
- **Goal:** faster filters, same results.
- **Files:** `robust/`, `locate/`, `results/phase10.md`.
- **Algorithm:** filters on several lanes; unsure lanes use Phase 2 code, as in [GEOS #1568](https://github.com/libgeos/geos/issues/1568).
- **Tests:** full suite; 10 million fuzz pairs, SIMD against scalar.
- **Exit:** identical output, and at least 1.2× faster at 1,000 vertices or more. Otherwise remove the code and record the numbers.
- **Rows that count**, fixed before the first measurement: the loops over the separate `xs` and `ys` are the only ones a filter fits. So each of the six plain `area/point` rows with 1,000 and 10,000 vertices has to be 1.2× faster, and no other row slower than noise (5%).
- **Done:** the six rows got 2.0 to 3.0 times faster, see [the numbers](results/phase10.md).
- **Risk → fallback:** lane proofs too costly → no SIMD, with the reason recorded.
- **Commit:** `Add SIMD filters`

### [x] Phase 11: threaded batch calls
- **Goal:** many pairs on many cores.
- **Files:** `batch/`, `cli/`, `bench/threads.py`, `parity/`.
- **Algorithm:** `thread::scope`, with disjoint `&mut` blocks of the output, cut so that each has about the same work. No locks.
- **Tests:** full suite with 1, 2, 3, 8 and 96 threads.
- **Exit:** byte-identical output for every thread count. Measured serial limit in the code. Benchmark against GEOS with the **same number of threads**, one context each.
- **Risk → fallback:** uneven work → smaller blocks.
- **Done:** the same bytes on 1, 2, 3, 8 and 96 threads, and [the times](results/phase11.md). A batch takes pairs of references, not indices, so that there is no index to check.
- **Commit:** `Add threaded batch calls`

### [x] Phase 12: decide on threads inside one pair
- **Goal:** a measured yes or no.
- **Files:** `README.md`, `results/`; code only if yes.
- **Algorithm:** split edge pairs, join the records, sort.
- **Tests:** pairs with 10,000 to 1,000,000 vertices.
- **Exit:** keep only if at least 2× faster on 8 threads with identical output.
- **Risk → fallback:** no gain → no code.
- **Done:** no. The split gained 1.50 times at most on 8 threads, and a wider one 2 to 3 times, but only for polygons that cross at almost each vertex: [the times](results/phase12.md). The trial also showed that our sort lacked the heapsort of `std::sort`, which is fixed.
- **Commit:** `Report threads inside one pair`

**Benchmark method (phases 9 to 12).** One idle machine, the same pairs from `bench/bench.py`. Rattle uses `o3 = True` **with proofs on**, never `--unproved`. GEOS is the 3.15.1 release build. Two warm-up and ten timed passes, three rounds, programs taking turns. Report median, load, compiler and processor flags. Compare result checksums before publishing a time.

**Final verification.** From a clean clone: `bazel build //...`, `bazel test //...`, `parity/run.sh --suite`, `parity/run.sh --fuzz 10000000 --seed 99`, then the benchmark. Confirm zero axioms and no module marked unproved. **Done:** [all clean](results/final.md).

## 7. Risks and open questions

| Risk | Response |
|---|---|
| **Proof effort is unknown.** It is the largest uncertainty in this plan | Phase 1 measures it. Parity comes first (Phase 7), so a stalled proof does not block a useful result |
| Rattle is two days old, unmaintained, with known holes | Pin the commit. Treat proofs as extra evidence, never as a reason to skip a parity test |
| The front end miscompiles silently | Parity runs on the real `o3` binary. Keep code plain |
| Our machine runs kernel 6.17; the threat model assumes Linux 6.18 | State it in `README.md`. Do not change the kernel |
| NVMe wipe on stop/start | Compiler and source on the root disk; only caches on NVMe |
| AnTT step limits on large functions | Small functions; split crates if needed |
| License: GEOS is LGPL-2.1, and the same rules can count as a derived work | Write from the JTS source under its [EDL licence](https://github.com/locationtech/jts/blob/master/LICENSES.md) and keep the notice. Not legal advice. **Decided for the release:** `repair/` follows GEOS closely, so the whole library is under LGPL-2.1 |
| No arm64 check | Accepted: Rattle has no ARM target |

**Questions.** None blocks phases 1 to 3. The default holds unless decided otherwise.
1. **GEOS bugs** (#1594, #1596, #1627): copy the wrong answers? **Default:** copy returned answers, return an error where GEOS crashes, and list each case. Same as zenc-geo.
2. **License:** write from JTS under the EDL? **Decided for the release:** `robust/` is, and the whole library is under LGPL-2.1, as GEOS.
3. **A module that cannot be proved total:** may it stay in the Rust dialect? **Default:** yes, listed in `README.md`.

**Not verified:** no Rattle code was compiled. The literature was not read again for this plan.
