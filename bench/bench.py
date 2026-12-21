#!/usr/bin/env python3
"""Times our cli and GEOS on the same pairs, one process and one core at a time.

    bench/bench.py [ROUNDS] [FILTER]      FILTER keeps the rows that contain it, such as "area/line 1000"

A row's pairs are made from a fixed seed: each A has 10 others, of about its own size and at random places around
it, so that some are apart, some cross and some are inside. In each round the programs take turns. Each one drops
two passes and times ten, and the table has the median of all rounds in microseconds for one call. A pass with a
prepared A also prepares it, once for its 10 others.
"""
import os
import random
import statistics
import struct
import subprocess
import sys
from math import cos, pi, sin
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CORE = os.environ.get("CORE", "4")
PROGRAMS = {"rattle": [ROOT / "bazel-bin/cli/cli"], "geos": [ROOT / "build/oracle"]}
OPS = {"intersects": 0, "covers": 8, "relate": 10}
KINDS = ("area/area", "area/line", "line/line", "area/point")
SIZES = {10: 100, 100: 100, 1000: 50, 10000: 20}  # vertices, and how many pairs
OTHERS = 10


def coordinates(points):
    return [500_000 + 1000 * x for x, _ in points], [4_600_000 + 1000 * y for _, y in points]


def ring(rnd, n, x, y, size):
    points = []
    wave = [(rnd.uniform(0, 0.15), k, rnd.uniform(0, 2 * pi)) for k in (2, 3, 5)]
    for i in range(n - 1):
        at = 2 * pi * i / (n - 1)
        r = size * (0.75 + sum(a * sin(k * at + p) for a, k, p in wave) / 2 + rnd.uniform(0, 2 / n))
        points.append((x + r * cos(at), y + r * sin(at)))
    return points + points[:1]


def line(rnd, n, x, y, size):
    at, points = rnd.uniform(0, 2 * pi), [(x, y)]
    for _ in range(n - 1):
        at += rnd.gauss(0, 0.3)
        x, y = x + 3 * size * cos(at) / n, y + 3 * size * sin(at) / n
        points.append((x, y))
    return points


def geometry(rnd, kind, n, spread, size):
    x, y = rnd.uniform(-spread, spread), rnd.uniform(-spread, spread)
    points = {"area": ring, "line": line}[kind](rnd, n, x, y, size) if kind != "point" else [(x, y)]
    words = struct.pack("<3Q", {"point": 0, "line": 1, "area": 3}[kind], 1, len(points))
    return words + b"".join(struct.pack("<2d", *xy) for xy in zip(*coordinates(points)))


def pairs(kind, n, count):
    rnd, out = random.Random(f"{kind} {n}"), []
    first, second = kind.split("/")
    for i in range(count):
        if i % OTHERS == 0:
            a = geometry(rnd, first, n, 0, 1)
        case = a + geometry(rnd, second, n, 1.2, rnd.uniform(0.1, 1))
        out.append(struct.pack("<Q", len(case) // 8) + case)
    return b"".join(out)


def main():
    rounds = int(sys.argv[1]) if len(sys.argv) > 1 else 3
    only = sys.argv[2] if len(sys.argv) > 2 else ""
    modes = ("", "prepared")
    print(f"Load before: {os.getloadavg()[0]:.2f}. Microseconds for a call, and how many times faster Rattle is.\n")
    print("| Pair | Vertices | Question | Rattle | GEOS | Ratio | Rattle, prepared | GEOS, prepared | Ratio |")
    print("|---|--:|---|--:|--:|--:|--:|--:|--:|")
    for kind in KINDS:
        for n, count in SIZES.items():
            for op, number in OPS.items():
                if only not in f"{kind} {n} {op}":
                    continue
                data, times, sums = pairs(kind, n, count), {}, set()
                for _ in range(rounds):
                    for mode in modes:
                        for name, program in PROGRAMS.items():
                            run = ["taskset", "-c", CORE, *program, "bench", str(number), *filter(None, [mode])]
                            *found, total = subprocess.run(run, input=data, capture_output=True, check=True).stdout.split()
                            times.setdefault((mode, name), []).extend(map(float, found))
                            sums.add((int(total)))
                if len(sums) != 1:
                    sys.exit(f"{kind} {n} {op}: the programs don't agree")
                cells = []
                for mode in modes:
                    ours, geos = (statistics.median(times[mode, name]) / 1000 for name in PROGRAMS)
                    cells += [f"{ours:.3g}", f"{geos:.3g}", f"{geos / ours:.2f}"]
                print(f"| {kind} | {n:,} | {op} | " + " | ".join(cells) + " |", flush=True)
    print(f"\nLoad after: {os.getloadavg()[0]:.2f}.")


if __name__ == "__main__":
    main()
