#!/usr/bin/env python3
"""Compares a program's results with GEOS, case by case. See the top of oracle.c for the formats.

    parity.py suite CASES.txt...          named cases
    parity.py fuzz COUNT SEED [nonfinite] [dense]
    parity.py primitives COUNT SEED       orientation and segment intersection
    parity.py digest COUNT SEED [nonfinite] [dense]   GEOS alone: a checksum, to compare two machines
    parity.py self-test                   checks the harness itself, with GEOS on both sides

ORACLE and SUBJECT name the two programs. SUBJECT is run as `SUBJECT run`, with cases on
standard input. The exit status is 0 only if there is no mismatch.
"""
import hashlib
import os
import struct
import subprocess
import sys
import tempfile
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
ORACLE = os.environ.get("ORACLE", str(HERE / "../build/oracle"))
SUBJECT = os.environ.get("SUBJECT", "")
NRESULTS, CRASH, HANG = 42, 4, 5
RECORD = 4 * NRESULTS
CHUNK = 2_000  # dense cases are slow, and a chunk has to end within TIMEOUT
TIMEOUT = int(os.environ.get("TIMEOUT", "300"))  # seconds for a chunk, and then for one case
REDUCE = 5                                       # mismatching cases to reduce in one run
COUNTS = ("cases", "match", "mismatch", "explained", "unsupported", "geos-self")


def call(args, data=b"", env=None, timeout=None):
    """The exit status (None if it ran too long), and what it wrote before it stopped."""
    try:
        p = subprocess.run(args, input=data, stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=timeout or TIMEOUT,
                           env={**os.environ, **(env or {})})
    except subprocess.TimeoutExpired as e:
        return None, e.stdout or b"", b""
    if p.returncode == 3 or p.returncode == 127:  # a fault of the harness, not a result
        sys.exit(f"{args[0]}: {p.stderr.decode(errors='replace').strip()}")
    return p.returncode, p.stdout, p.stderr


def checked(args, data=b""):
    status, out, err = call(args, data)
    if status != 0:
        sys.exit(f"{' '.join(args)} ended with {status}: {err.decode(errors='replace').strip()}")
    return out


def split(cases):
    """The start of each case, and the end of the last."""
    at, starts = 0, [0]
    while at < len(cases):
        at += 8 + 8 * struct.unpack_from("<Q", cases, at)[0]
        starts.append(at)
    return starts


def results(program, cases, each_call=False, env=None):
    """Runs all cases, and goes on after one that crashes or hangs."""
    out, starts, done = b"", None, 0
    while True:
        status, got, _ = call([program, "run"], cases[starts[done]:] if starts else cases, env)
        got = got[:len(got) // RECORD * RECORD]
        out += got
        done += len(got) // RECORD
        if status == 0:
            return out
        env = None  # a planted fault happens once
        starts = starts or split(cases)
        if done == len(starts) - 1:
            return out
        case, fault = cases[starts[done]:starts[done + 1]], HANG if status is None else CRASH
        if each_call:
            for k in range(NRESULTS):
                s, word, _ = call([program, "one", str(k)], case, timeout=20)
                out += word if s == 0 and len(word) == 4 else struct.pack("<I", HANG if s is None else CRASH)
        else:
            out += struct.pack("<I", fault) * NRESULTS
        done += 1
        if done == len(starts) - 1:
            return out


def compare(geos, other):
    with tempfile.TemporaryDirectory() as d:
        a, b = Path(d, "geos"), Path(d, "other")
        a.write_bytes(geos)
        b.write_bytes(other)
        lines = checked([ORACLE, "compare", str(a), str(b)]).decode().splitlines()
    found = []
    for line in lines[:-1]:
        _, case, rest = line.split(" ", 2)
        found.append((int(case), rest))
    return [int(n) for n in lines[-1].split()[1:]], found


def check(cases, env=None):
    return compare(results(ORACLE, cases, each_call=True), results(SUBJECT, cases, env=env))


# ---- Reducing a mismatch

def decode(words, at):
    kind, n = words[at], words[at + 1]
    at += 2
    parts = []
    for _ in range(1 if kind <= 2 else n):
        if kind <= 3:
            size = words[at]
            parts.append([words[at + 1 + 2 * i:at + 3 + 2 * i] for i in range(size)])
            at += 1 + 2 * size
        else:
            part, at = decode(words, at)
            parts.append(part)
    return (kind, parts), at


def encode(g):
    kind, parts = g
    out = [kind, len(parts)]
    for p in parts:
        out += [len(p)] + [w for xy in p for w in xy] if kind <= 3 else encode(p)
    return out


def smaller(g):
    """Each geometry with one member, ring or vertex less, and each member alone."""
    kind, parts = g
    for i, p in enumerate(parts):
        if kind > 3:
            yield p
            yield kind, parts[:i] + parts[i + 1:]
            for q in smaller(p):
                if kind == 7 or q[0] == p[0]:
                    yield kind, parts[:i] + [q] + parts[i + 1:]
            continue
        if i > 0:
            yield kind, parts[:i] + parts[i + 1:]
        closed = len(p) > 1 and p[0] == p[-1]
        for j in range(len(p) - closed):
            q = p[:j] + p[j + 1:]
            if closed and j == 0:
                q = q[:-1] + q[:1]
            yield kind, parts[:i] + [q] + parts[i + 1:]


def pack(a, b):
    words = encode(a) + encode(b)
    return struct.pack(f"<{len(words) + 1}Q", len(words), *words)


def reduce(case, what, env=None):
    """The smallest case that this finds with a mismatch in the same call."""
    words = struct.unpack(f"<{len(case) // 8 - 1}Q", case[8:])
    words = list(words)
    a, at = decode(words, 0)
    b, _ = decode(words, at)
    call_name = what.rsplit(" ", 2)[0]
    while True:
        tries = [(x, b) for x in smaller(a)] + [(a, x) for x in smaller(b)]
        if not tries:
            break
        _, found = check(b"".join(pack(*t) for t in tries), env)
        hits = [i for i, rest in found if rest.rsplit(" ", 2)[0] == call_name]
        if not hits:
            break
        a, b = tries[hits[0]]
    return pack(a, b)


def report(name, case, what):
    small = reduce(case, what)
    text = checked([ORACLE, "wkt"], small).decode().strip()
    print(f"  {name}: {what}\n    {text}")
    with open(HERE / "cases/found.txt", "a") as f:
        f.write(f"{name}: {what}\t{text}\n")


# ---- Runs

def total(rows):
    return [sum(column) for column in zip(*rows)]


def finish(title, counts):
    print(f"{title}: " + ", ".join(f"{n} {name}" for n, name in zip(counts, COUNTS)))
    return counts[2] == 0


def suite(paths):
    text = b"".join(Path(p).read_bytes() for p in paths)
    status, cases, err = call([ORACLE, "read"], text)
    if status != 0:
        sys.exit(f"oracle read ended with {status}")
    lines = [line.split("\t", 1) for line in err.decode().splitlines()]
    names = [n for kind, n in lines if kind == "case"]
    unread = [n for kind, n in lines if kind == "unread"]
    if not names:
        sys.exit("no cases")
    counts, found = check(cases)
    starts, shown = split(cases), set()
    for i, what in found:
        if i not in shown and len(shown) < REDUCE:
            shown.add(i)
            report(names[i], cases[starts[i]:starts[i + 1]], what)
    print(f"{len(unread)} cases that GEOS can't read, or with a curve: {', '.join(unread[:8])}{' ..' if len(unread) > 8 else ''}")
    return finish("suite", counts)


def generate(seed, start, count, kinds):
    return checked([ORACLE, "gen", str(seed), str(start), str(count)] + list(kinds))


def fuzz(count, seed, kinds):
    def chunk(start):
        n = min(CHUNK, count - start)
        return start, *check(generate(seed, start, n, kinds))

    rows, shown = [], 0
    with ThreadPoolExecutor(os.cpu_count()) as pool:
        for start, counts, found in pool.map(chunk, range(0, count, CHUNK)):
            rows.append(counts)
            last = None
            for i, what in found:
                if i != last and shown < REDUCE:
                    last, shown = i, shown + 1
                    tag = f"fuzz {seed}:{start + i}{''.join(' ' + kind for kind in kinds)}"
                    report(tag, generate(seed, start + i, 1, kinds), what)
    return finish(f"fuzz seed {seed}{''.join(' ' + kind for kind in kinds)}", total(rows))


def digest(count, seed, kinds):
    def chunk(start):
        cases = generate(seed, start, min(CHUNK, count - start), kinds)
        geos = results(ORACLE, cases, each_call=True)
        words = memoryview(geos).cast("I")
        bad = [i for i in range(0, len(words), NRESULTS) if CRASH in words[i:i + NRESULTS] or HANG in words[i:i + NRESULTS]]
        return hashlib.sha256(cases).digest(), hashlib.sha256(geos).digest(), [start + i // NRESULTS for i in bad]

    with ThreadPoolExecutor(os.cpu_count()) as pool:
        rows = list(pool.map(chunk, range(0, count, CHUNK)))
    crashes = [i for row in rows for i in row[2]]
    for name, k in (("cases", 0), ("geos", 1)):
        print(f"{name} {hashlib.sha256(b''.join(row[k] for row in rows)).hexdigest()}")
    print(f"GEOS crashed or hung in {len(crashes)} of {count} cases: {crashes[:20]}")
    return True


def primitives(count, seed):
    geos, chunk = os.environ["PRIMITIVES"], 200_000

    def differing(start):
        cases = checked([geos, "gen", str(seed), str(start), str(min(chunk, count - start))])
        a, b = checked([geos, "run"], cases), checked([SUBJECT, "primitives"], cases)
        assert len(a) == len(b) == len(cases) > 0, "a program left out a case"
        kinds = Counter(memoryview(a).cast("Q")[2::8])
        bad = [] if a == b else [i for i in range(0, len(a), 64) if a[i:i + 64] != b[i:i + 64]]
        return kinds, [(start + i // 64, cases[i:i + 64], a[i:i + 64], b[i:i + 64]) for i in bad]

    kinds, found = Counter(), []
    with ThreadPoolExecutor(os.cpu_count()) as pool:
        for k, bad in pool.map(differing, range(0, count, chunk)):
            kinds += k
            found += bad
    for case, points, a, b in found[:REDUCE]:
        print(f"  {case}: {' '.join(float.hex(v) for v in struct.unpack('<8d', points))}")
        print(f"    GEOS {a.hex(' ', 8)}\n    ours {b.hex(' ', 8)}")
    names = {0: "apart", 1: "touch", 2: "proper", 3: "overlap", 9: "error"}
    print(f"primitives seed {seed}: {count} cases, {len(found)} mismatch ("
          + ", ".join(f"{kinds[k]} {name}" for k, name in names.items()) + ")")
    return not found


def self_test():
    """Uses GEOS on both sides, and plants a wrong answer, a crash and a hang on one."""
    global SUBJECT, TIMEOUT, check
    SUBJECT = ORACLE
    cases = generate(1, 0, 3000, [])
    assert cases == generate(1, 0, 3000, []), "the same seed gave other cases"
    assert cases == generate(1, 0, 1000, []) + generate(1, 1000, 2000, []), "a case depends on the run"
    assert cases != generate(2, 0, 3000, []), "the seed does nothing"
    dense = generate(1, 0, 300, ["dense"])
    assert dense == generate(1, 0, 100, ["dense"]) + generate(1, 100, 200, ["dense"]), "a dense case depends on the run"
    assert len(dense) > len(generate(1, 0, 300, [])), "dense does nothing"

    odd = generate(1, 0, 3000, ["nonfinite"])
    for data in (cases, odd):
        counts, found = check(data)
        # GEOS's own crashes are counted against the subject, so they are all that may differ.
        assert all(what.endswith("CRASH") for _, what in found), found[:3]

    counts, found = check(cases, {"PLANT": "error:1234"})
    assert [i for i, w in found if not w.endswith("CRASH")] == [1234], "missed a planted wrong answer"
    counts, found = check(cases, {"PLANT": "crash:77"})
    assert sum(i == 77 for i, _ in found) == NRESULTS, "missed a planted crash"
    TIMEOUT, keep = 5, TIMEOUT
    counts, found = check(generate(1, 0, 50, []), {"PLANT": "hang:7"})
    TIMEOUT = keep
    assert sum(i == 7 and w.endswith("HANG") for i, w in found) == NRESULTS, "missed a planted hang"

    # Text keeps every bit, so a reduced case in found.txt is the case that failed.
    lines = checked([ORACLE, "wkt"], cases).decode().splitlines()
    status, again, err = call([ORACLE, "read"], "".join(f"c\t{l}\n" for l in lines).encode())
    unread = [i for i, l in enumerate(err.decode().splitlines()) if l.startswith("unread")]
    starts = split(cases)
    kept = b"".join(cases[starts[i]:starts[i + 1]] for i in range(len(lines)) if i not in set(unread))
    assert status == 0 and again == kept, "text lost a bit"

    # A fault that stays in one call reduces to a case that still has it.
    words = struct.unpack(f"<{starts[1] // 8 - 1}Q", cases[8:starts[1]])
    a, at = decode(list(words), 0)
    b, end = decode(list(words), at)
    assert end == len(words) and pack(a, b) == cases[:starts[1]], "decode and encode disagree"
    small = reduce(cases[:starts[1]], "touches(A,B) x y", {"PLANT": "error:0"})
    assert len(small) < starts[1], "the reducer removed nothing"

    # A fault that needs one vertex reduces to a smaller case that still has that vertex.
    vertex, real = struct.pack("<2Q", 0x1234, 0x5678), check
    line = (1, [[[i, i] for i in range(9)] + [[0x1234, 0x5678]] + [[i, i] for i in range(9)]])

    def faulty(tries, env=None):
        at = split(tries)
        return [], [(i, "touches(A,B) x y") for i in range(len(at) - 1) if vertex in tries[at[i]:at[i + 1]]]

    check = faulty
    small = reduce(pack(line, line), "touches(A,B) x y")
    check = real
    assert vertex in small and len(small) < 100, "the reducer lost the fault, or kept too much"
    print(f"self-test passed ({len(unread)} of {len(lines)} cases have no text form)")
    return True


def main(args):
    if args[:1] in (["fuzz"], ["digest"]) and not set(args[3:]) <= {"nonfinite", "dense"}:
        sys.exit(__doc__)
    if args[:1] == ["self-test"]:
        return self_test()
    if args[:1] == ["digest"] and len(args) >= 3:
        return digest(int(args[1]), int(args[2]), args[3:])
    if not SUBJECT:
        sys.exit("SUBJECT is not set")
    if args[:1] == ["primitives"] and len(args) == 3:
        return primitives(int(args[1]), int(args[2]))
    if args[:1] == ["suite"] and len(args) > 1:
        return suite(args[1:])
    if args[:1] == ["fuzz"] and len(args) >= 3:
        return fuzz(int(args[1]), int(args[2]), args[3:])
    sys.exit(__doc__)


if __name__ == "__main__":
    sys.exit(0 if main(sys.argv[1:]) else 1)
