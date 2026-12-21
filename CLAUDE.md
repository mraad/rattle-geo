# rattle-geo

OGC spatial predicates in Rattle, with the exact answers of GEOS 3.15.1. Read `README.md` first, then `docs/GUIDE.md` for use, and `PLAN.md`
for the design, the decisions and what each phase found.

## Where things stand (2026-12-20)

- All 12 phases of `PLAN.md` are done, and the final check is clean: `results/final.md`. The guide and the examples are done. An audit then closed a hole in the gate and three slow spots: `results/audit.md`. Nothing is in progress.
- `repair/` has `is_valid` and `repair`, as GEOSisValid and GEOSMakeValid with the linework rule: `results/repair.md`. It returns an error where GEOS
  may snap, for NaN and infinity, and at extreme scales: `parity/known.md`.
- Ideas that nobody asked for yet:
  - Lines that cross at almost each vertex take 1.2 to 1.6 times as long as in GEOS. `Indexed::own` in `edges/src/meet.rt` takes most of that: `results/phase12.md`.
  - `batch/` doesn't prepare shapes, so many questions about one shape gain nothing from that there.
- Tried and dropped: threads inside one pair (`results/phase12.md`).
- `server/` is an MCP server, outside the Bazel build: GEOS makes shapes, and `cli` on a machine repairs them and answers questions. After a change to `cli` or `repair/`, run `server/install.sh HOST` again. Its tests: `server/test_server.py`.

## Rules

- Correct, then simple, then fast, then parallel.
- GEOS is the judge. It is for tests only: the library never links it. Copy its wrong answers, and return an error where it crashes. New cases go in `parity/known.md`,
  and the user hears about them.
- Look into every mismatch. Never loosen or skip a test to hide one.
- Never weaken a contract, and never add `proved = False`, `unproved` or `axioms` to get a pass.
- Keep arithmetic operation by operation as in GEOS: no `mul_add`, no "better" formulas.
- A change to the library: branch, `./gate.sh` on at least one machine, one `/code-review`, push, PR, squash-merge. Ask before you merge, unless the user said so.
  Never commit or push what fails the gate. For documents, building what they show is enough.

## Machines

Rattle needs x86-64 Linux, so nothing builds on a Mac or on ARM. `CLAUDE.local.md`, which git ignores, names the machines.

- `./on.sh HOST 'bazel test //index:index_test'` sends this tree to a machine and runs a command there. It replaces `~/rattle-work/geo`, so never use it on a machine where one
  of your own jobs still runs. Split work over several machines with other seeds.
- Plain ssh needs `-o BatchMode=yes -o RemoteCommand=none -o RequestTTY=no`.
- Time things only on an idle machine, and always on the same one.
- Stop only what you started. Run `bazel shutdown` when done. `pkill -f` over ssh kills its own shell.
- Rattle's own docs are in its `rattle/docs`: GUIDE, REFERENCE and BY_HAND. It is pinned at commit `3237c149`.

## Working on proofs

- `bazel run //PKG:PKG.dev` is fast but gives no verdict, and skips the tests. A test that can't be proved fails the whole build, so run `bazel test //PKG:PKG_test` before
  anything long. If a build fails, the old program is still there: never time or test without checking the exit code.
- `auto` in `proofs/Lib.antt` proves most goals. Loops need an invariant, and a measure if they are in total code, in `proofs/Invariants.antt`: `loop-VAR`, `loop-VAR-measure`, and
  `loop-VAR-2` for a second loop on the same variable. `VAR` is the first variable that the loop changes.
- For a borrow, an invariant says `length now.items.now`, and a measure says `length now.items`. For a `&mut`, the invariant says `now.items.old`.
- `for i in (0..n).rev()` loses the range. Count down with `while` instead.
- An index that is hard to prove: check it, and return `Stop::Fault`. The cli panics on that, so the parity tests catch it.
- Two crates can't have the same name, also not in `examples/`.
- `.rt` is plain Rattle and `.rs` its Rust dialect, where overflow and bad indexes panic.

## Files that git leaves out

`build/pip/` has the input of the time zone example, and `answers.csv`, with the result of each point. `docs/GUIDE.md` section 6 makes them again.
