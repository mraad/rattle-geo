#!/usr/bin/env bash
# Builds and runs the examples, and compares what they write with expected.txt.
set -euo pipefail
cd "$(dirname "$0")/.."
bazel build //examples/...
for name in contracts square repaired predicates points many_pairs proved; do
	echo "== $name"
	"bazel-bin/examples/$name/$name"
done | tee /dev/stderr | diff examples/expected.txt -
echo "The examples write what they should."
