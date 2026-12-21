#!/usr/bin/env bash
# The GEOS parity tests.
#
#   parity/run.sh --self-test                         the harness itself; needs no Rattle
#   parity/run.sh --suite                             XML, WKT from GEOS's unit tests, and cases/*.txt
#   parity/run.sh --fuzz COUNT --seed N [--nonfinite] [--dense]
#   parity/run.sh --batch COUNT --seed N               batch calls on 1 to 96 threads against single calls
#   parity/run.sh --primitives COUNT --seed N          orientation and segment intersection, bit for bit
#   parity/run.sh --digest COUNT --seed N [--nonfinite] [--dense]   GEOS alone, to compare two machines
#   parity/run.sh --valid COUNT --seed N               GEOSisValid on the suite and on random cases of each kind
#   parity/run.sh --repair COUNT --seed N              GEOSMakeValid (linework) the same way
#
# SUBJECT is the program to test. By default that is the cli that Bazel built.
# GEOS_CONFIG names the geos-config of GEOS 3.15.1, if it isn't on the PATH.
set -euo pipefail
cd "$(dirname "$0")/.."
GEOS_TAG=3.15.1
GEOS_COMMIT=355bdf141fbe22ba87d80c8324fc23213bfe7bcd
JTS_COMMIT=2bedbab61d007fbeb0d61696fdc8cf50bf05edeb

if [ -z "${GEOS_CONFIG:-}" ]; then
	GEOS_CONFIG=$HOME/.local/geos-$GEOS_TAG/bin/geos-config
	[ -x "$GEOS_CONFIG" ] || GEOS_CONFIG=geos-config
fi
mkdir -p build
lib=$("$GEOS_CONFIG" --prefix)/lib
/usr/bin/cc -c -O2 -std=gnu11 -Wall -Wextra -Werror -ffp-contract=off $("$GEOS_CONFIG" --cflags) parity/oracle.c -o build/oracle.o
/usr/bin/c++ -O2 -std=c++17 -Wall -Wextra -Werror -ffp-contract=off -DUSE_UNSTABLE_GEOS_CPP_API $("$GEOS_CONFIG" --cflags) \
	parity/floating.cpp build/oracle.o -o build/oracle.new $("$GEOS_CONFIG" --clibs) -L"$lib" -lgeos -lm -pthread -Wl,-rpath,"$lib"
mv build/oracle.new build/oracle
export ORACLE=$PWD/build/oracle SUBJECT=${SUBJECT:-$PWD/bazel-bin/cli/cli}

# source NAME URL COMMIT
source_at() {
	[ -e "build/src/$1/.complete" ] && return
	rm -rf "build/src/$1"
	git init -q "build/src/$1"
	git -C "build/src/$1" fetch -q --depth 1 "$2" "$3"
	git -C "build/src/$1" checkout -q FETCH_HEAD
	touch "build/src/$1/.complete"
}

make_suite() {
	source_at "geos-$GEOS_TAG" https://github.com/libgeos/geos.git "$GEOS_COMMIT"
	source_at jts https://github.com/locationtech/jts.git "$JTS_COMMIT"
	python3 parity/xml2cases.py "build/src/geos-$GEOS_TAG" build/src/jts > build/suite.txt
}

need_subject() { [ -x "$SUBJECT" ] || { echo "run.sh: no $SUBJECT: run bazel build //cli" >&2; exit 2; }; }

mode=${1:-}; shift || true
case $mode in
--self-test) python3 parity/parity.py self-test ;;
--suite)
	make_suite
	need_subject
	python3 parity/parity.py suite parity/cases/*.txt build/suite.txt
	;;
--valid | --repair)
	count=$1 seed=1; shift
	[ "${1:-}" != --seed ] || seed=$2
	make_suite
	need_subject
	what=${mode#--}
	rm -rf "build/$what"; mkdir -p "build/$what"
	# The fixed cases, and the random ones of each kind in 8 parts, all at the same time: 25 processes.
	part() {
		local at=build/$what/$1; shift
		"$@" > "$at.cases" 2> "$at.err" && "$SUBJECT" "$what" < "$at.cases" > "$at.ours" 2>> "$at.err" &&
			"$ORACLE" "compare-$what" "$at.ours" < "$at.cases" > "$at.report" 2>> "$at.err" ||
			{ echo "run.sh: part $at failed" >&2; tail -3 "$at.err" >&2; return 1; }
	}
	fixed() { cat parity/cases/*.txt build/suite.txt | "$ORACLE" read; }
	jobs=()
	part suite fixed & jobs+=($!)
	for k in 0 1 2 3 4 5 6 7; do
		from=$((count * k / 8)) to=$((count * (k + 1) / 8))
		for kind in "" nonfinite dense; do
			part "random$kind-$k" "$ORACLE" gen "$seed" "$from" $((to - from)) $kind & jobs+=($!)
		done
	done
	failed=0
	for job in "${jobs[@]}"; do wait "$job" || failed=1; done
	[ $failed = 0 ]
	cat "build/$what"/*.report | grep -m 20 -A3 '^mismatch' | cut -c1-400 || true
	# The sum of the parts' last lines, number by number.
	tail -q -n 1 "build/$what"/*.report | python3 -c '
import re, sys
lines = sys.stdin.read().splitlines()
sums = iter([sum(column) for column in zip(*([int(n) for n in re.findall(r"\d+", line)] for line in lines))])
print(re.sub(r"\d+", lambda _: str(next(sums)), lines[0]))'
	! grep -q '^mismatch' "build/$what"/*.report
	;;
--fuzz | --digest | --primitives | --batch)
	count=$1 seed=1 kinds=(); shift
	while [ $# -gt 0 ]; do
		case $1 in
		--seed) seed=$2; shift 2 ;;
		--nonfinite | --dense) kinds+=("${1#--}"); shift ;;
		*) echo "run.sh: unknown option $1" >&2; exit 2 ;;
		esac
	done
	[ "$mode" = --digest ] || need_subject
	if [ "$mode" = --primitives ]; then
		# GEOS's C++ headers need the flag, and its classes are the ones that relate uses.
		/usr/bin/c++ -O2 -std=c++17 -Wall -Wextra -Werror -ffp-contract=off -DUSE_UNSTABLE_GEOS_CPP_API \
			$("$GEOS_CONFIG" --cflags) parity/primitives.cpp -o build/primitives -L"$lib" -lgeos -Wl,-rpath,"$lib"
		export PRIMITIVES=$PWD/build/primitives
	fi
	if [ "$mode" = --batch ]; then
		make_suite
		{
			cat parity/cases/*.txt build/suite.txt | "$ORACLE" read 2> build/batch.names
			for kind in "" nonfinite dense; do "$ORACLE" gen "$seed" 0 "$count" $kind; done
			python3 -c 'import sys; sys.path.insert(0, "bench"); import bench
for kind in bench.KINDS: sys.stdout.buffer.write(bench.pairs(kind, 10000, 20))'
		} > build/batch.cases
		"$SUBJECT" < build/batch.cases > build/batch.single
		for threads in 1 2 3 8 96; do
			"$SUBJECT" batch $threads < build/batch.cases > build/batch.many
			cmp build/batch.single build/batch.many
			echo "batch: $threads threads: the same $(wc -c < build/batch.many) bytes"
		done
		exit
	fi
	python3 parity/parity.py "${mode#--}" "$count" "$seed" ${kinds[@]+"${kinds[@]}"}  # an empty list is an error in bash 3
	;;
*) sed -n '2,15p' "$0" >&2; exit 2 ;;
esac
