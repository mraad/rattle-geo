#!/usr/bin/env python3
"""Times batches with our cli and GEOS, on the same pairs and with the same limit on threads.

GEOS always uses that many. Ours uses fewer if the batch is too small for them.

    bench/threads.py [ROUNDS]

Both cut the pairs into one block for each thread, by their vertices, and start the threads in each pass. Threads run on the first
processors; 0 to 47 are cores of their own on our machine, and the rest are their second halves.
"""
import os
import statistics
import subprocess
import sys

from bench import PROGRAMS, pairs

OPS = {"intersects": 0, "relate": 10}
THREADS = (1, 2, 8, 48, 96)
# The last one has its small pairs first, which is hard on equal blocks.
BATCHES = {
    "50,000 area/area, 10 vertices": [("area/area", 10, 50_000)],
    "20,000 area/line, 100": [("area/line", 100, 20_000)],
    "2,000 area/area, 1,000": [("area/area", 1000, 2000)],
    "5,000 area/line, 10 to 10,000": [("area/line", 10, 3000), ("area/line", 100, 1500), ("area/line", 1000, 450), ("area/line", 10000, 50)],
}


def main():
    rounds = int(sys.argv[1]) if len(sys.argv) > 1 else 3
    print(f"Load before: {os.getloadavg()[0]:.2f}. Milliseconds for a batch, and how many times faster than on one thread.\n")
    print("| Pairs | Question | Threads | Rattle | Gain | GEOS | Gain | GEOS / Rattle |")
    print("|---|---|--:|--:|--:|--:|--:|--:|")
    for name, parts in BATCHES.items():
        data = b"".join(pairs(*part) for part in parts)
        count = sum(part[2] for part in parts)
        for op, number in OPS.items():
            alone, sums = {}, set()
            for threads in THREADS:
                times = {}
                for _ in range(rounds):
                    for program, path in PROGRAMS.items():
                        run = ["taskset", "-c", f"0-{threads - 1}", *path, "bench", str(number), "threads", str(threads)]
                        *found, total = subprocess.run(run, input=data, capture_output=True, check=True).stdout.split()
                        times.setdefault(program, []).extend(map(float, found))
                        sums.add(int(total))
                if len(sums) != 1:
                    sys.exit(f"{name} {op}: the answers differ")
                ours, geos = (statistics.median(times[program]) * count / 1e6 for program in PROGRAMS)
                alone = alone or {"ours": ours, "geos": geos}
                print(f"| {name} | {op} | {threads} | {ours:.3g} | {alone['ours'] / ours:.1f} | {geos:.3g} | "
                      f"{alone['geos'] / geos:.1f} | {geos / ours:.2f} |", flush=True)
    print(f"\nLoad after: {os.getloadavg()[0]:.2f}.")


if __name__ == "__main__":
    main()
