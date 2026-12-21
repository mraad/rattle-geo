#!/usr/bin/env bash
# The gate before a merge: builds and tests this tree on a machine, and compares it with GEOS.
#
#   ./gate.sh HOST [COUNT] [SEED]      3 * COUNT + COUNT / 10 random cases, and COUNT / 30 for validity and repair;
#                                     600000 and 1 if left out
#
# It fails if a proof, a test, an example or an answer does. Give each machine its own seed.
set -euo pipefail
cd "$(dirname "$0")"
host=${1:?which machine?} count=${2:-600000} seed=${3:-1}
./on.sh "$host" "set -euo pipefail
# Proving is the default, so no build file has to name it. One example has that name itself.
if grep -rnwE --include='BUILD*' --include='*.bzl' 'proved|unproved|axioms' . | grep -v ':    name = .proved.,\$'; then echo 'gate: a build file may skip a proof'; exit 1; fi
bazel build //... > ../gate.log 2>&1 || { grep -A12 '^error' ../gate.log | cut -c1-200 | head -60; exit 1; }
if grep -i axiom ../gate.log; then exit 1; fi
bazel test //... 2>&1 | grep -E 'FAIL|tests? pass'
examples/run.sh 2>&1 | tail -1
# GEOS rounds a product before it adds, so a fused operation could change a bit.
objdump -d bazel-bin/cli/cli > ../cli.s
grep -qE 'v?mul[sp]d' ../cli.s || { echo 'gate: no product in the disassembly, so it shows nothing'; exit 1; }
if grep -qE 'vfn?m(add|sub)' ../cli.s; then echo 'gate: the program has a fused operation'; exit 1; fi
parity/run.sh --self-test
parity/run.sh --primitives 2000000 --seed $seed | tail -1
parity/run.sh --suite 2> ../gate.err | tail -1
parity/run.sh --batch 1000 --seed $seed | tail -1
for kinds in '' --nonfinite '--dense --nonfinite'; do parity/run.sh --fuzz $count --seed $seed \$kinds | tail -1 | cut -c1-200; done
parity/run.sh --fuzz $((count / 10)) --seed $seed --dense | tail -1 | cut -c1-200
parity/run.sh --valid $((count / 30)) --seed $seed | tail -1
parity/run.sh --repair $((count / 30)) --seed $seed | tail -1
echo 'gate: all clean'"
