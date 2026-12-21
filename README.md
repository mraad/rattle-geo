# rattle-geo

The OGC spatial predicates in [Rattle](https://github.com/anthropics/rattle), with the results of GEOS 3.15.1.

**Status: all predicates work for all types, also with a NaN or an infinity.** `repair/` checks validity and repairs shapes, as
`GEOSisValid` and `GEOSMakeValid` do, but returns an error for some shapes: see [its results](results/repair.md). The whole library is proved to never
panic, and all but `batch/` to always end. It is faster than GEOS for most shapes and sizes, but not all: see
[the final check](results/final.md), and [the audit](results/audit.md) for what changed since.
A single call uses one thread, since [more gained too little](results/phase12.md). `batch/` uses many threads for many pairs.
[PLAN.md](PLAN.md) has the phases. Rattle is a research preview, so this is an experiment.

## Why this project exists

I have always been interested in new languages for AI. I have come to think that Python, or even Rust, is not the right choice for AI
and agentic code generation. I believe code mode is the proper way to interpret a task: let the agent write the code and do the work,
without needing Python or Rust.

The new Rattle language is the direction that I think Anthropic is taking for AI in this agentic workspace. This project adds a
geospatial twist. It re-implements GEOS in Rattle, for use by an agent, and aims for parity with it.

I understand that this is experimental, but I believe that it is the correct direction.

### How the project applies this

1. **An agent writes code faster than a person can review it.** So the language has to do more of the checking. Rattle's compiler
   checks proofs, so a whole class of faults can't get through a build.
2. **A proof isn't enough.** It shows that the code is safe and ends, not that a geometric answer is right. GEOS is the judge for that,
   and the parity tests compare millions of answers with it.
3. **Geometry is a hard test.** It is full of rounding and odd cases, and a wrong answer looks just like a right one.
4. **An agent needs tools, not just a library.** So `server/` lets a chat make shapes, repair them and ask questions about them.

### Room for improvement

So far this covers the predicates, the matrix, validity and repair with the linework rule. It is a part of GEOS, not all of it. Ideas for later:

- More of GEOS in Rattle: buffer, intersection, difference and union. The MCP server uses GEOS itself for those today.
- Repair the shapes that `repair` refuses today, where GEOS moves points: [known.md](parity/known.md).
- Prepared shapes in `batch/`, for many questions about one shape.
- Faster answers for lines that cross at almost each vertex, where GEOS is still ahead: [the times](results/phase12.md).

## Setup

You need x86-64 Linux, Rust and [Bazelisk](https://github.com/bazelbuild/bazelisk).

1. Clone Rattle at commit `3237c1496bb7566637d2bacf51c67d8c984d4e56`.
2. Run `rustup target add x86_64-unknown-linux-musl` in its `antt/`, then `./bootstrap.sh` in its `rattle/`.
   This took 1 hour 56 minutes with `JOBS=64`. Or copy `rattle/build/rattle` from a machine that has it.
3. Put this line in `user.bazelrc` here: `common --override_module=rattle=/path/to/rattle/rattle`
4. For the parity tests, install GEOS 3.15.1 in `~/.local/geos-3.15.1`, or set `GEOS_CONFIG`.

`./on.sh HOST 'COMMAND'` sends this tree to a machine and runs a command there. Rattle's path differs between
machines, so it takes `user.bazelrc` from `~/rattle-work/` on that machine, and not from here. It also finds
`bazel` in `~/rattle-work/bin`.

## Commands

```
bazel build //...                                  # checks every proof
bazel test //...                                   # unit tests
./gate.sh HOST                                     # all checks before a merge, on another machine
parity/run.sh --self-test                          # the harness itself
parity/run.sh --primitives 100000000 --seed 1      # orientation and segment intersection, bit for bit
parity/run.sh --suite                              # GEOS and JTS test cases
parity/run.sh --fuzz 200000 --seed 1 [--nonfinite] [--dense]
parity/run.sh --batch 3000 --seed 1                # 1 to 96 threads against single calls, byte for byte
parity/run.sh --valid 20000 --seed 1               # GEOSisValid, on the suite and random shapes
parity/run.sh --repair 20000 --seed 1              # GEOSMakeValid with the linework rule, the same way
bench/bench.py 3                                   # times against GEOS; build both programs first
bench/threads.py 3                                 # the same for batches
```

[The overview](docs/OVERVIEW.md) explains the project to a new reader. [The guide](docs/GUIDE.md) shows how to use the library, and ends with a check of 1,000,000 points in time zones against GEOS.
[examples/](examples/README.md) has small programs, also for Rattle itself.
[server/](server/README.md) has an MCP server: GEOS makes shapes (buffer, cut, split, dissolve), and rattle-geo repairs them and answers questions about them.

## What the proofs cover

A build proves that the library has no undefined behavior, never panics and always ends. The entry point is
`relate/`, and the other crates are its parts. `batch/` asks one question about many pairs on many threads. It is proved to never
panic, but not to end, since Rattle has no such proof for its scoped threads. It ends the program if Linux refuses a thread. Only the test program `cli/` and the examples may panic. As for any
Rattle program, the stack or the heap can still run out.

More is proved of some crates:

- `geometry/`: each index that a geometry holds is in range.
- `rules/`: the order of the updates doesn't change the matrix, an early answer is also the last one, a pattern
  matches as its spec says, and the boundary of lines holds just the points that are an end of an odd number of them.

In `edges/`, `locate/`, `relate/` and `repair/`, some indexes aren't proved to be in range. The code checks those, and returns the
error `Fault` if one isn't. That would be a fault in this library. It never came up in the parity tests, which crash
on it.

A build doesn't prove that the answers equal those of GEOS. Only the parity tests show that.

Rattle's threat model assumes Linux 6.18. Our machines run other kernels.

## License

Copyright (c) 2026 mraad. This library is free software under the GNU Lesser General Public License, version 2.1: see [LICENSE](LICENSE).
That is the license of [GEOS](https://libgeos.org), whose algorithms it follows closely, above all in `repair/`. It comes without any warranty.

`robust/` is written from JTS, under the license in [LICENSE-JTS](LICENSE-JTS). GEOS is linked only by
`parity/oracle.c`, `parity/floating.cpp` and `parity/primitives.cpp`, which are separate test programs, and used by the MCP server through Shapely.
