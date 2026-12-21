#!/usr/bin/env python3
"""Collects geometry pairs from the pinned GEOS and JTS sources as parity cases.

    xml2cases.py <source root>... > cases.txt

Reads every XML test file with geometries, and the WKT strings in the GEOS RelateNG unit
tests. A line is: name, A, B and the results that the file states, separated by tabs.
"""
import re
import sys
import xml.etree.ElementTree as ET
from itertools import combinations
from pathlib import Path

OPS = {o.lower(): o for o in ("intersects disjoint equals touches crosses within contains "
                             "overlaps covers coveredBy relate").split()} | {"equalstopo": "equals"}
WKT = re.compile(r"\s*(MULTI)?(POINT|LINESTRING|LINEARRING|POLYGON|GEOMETRYCOLLECTION)\b", re.I)


def clean(text):
    return " ".join((text or "").split())


def from_xml(path, name):
    try:
        root = ET.parse(path).getroot()
    except ET.ParseError as e:
        print(f"xml2cases: {name}: {e}", file=sys.stderr)
        return
    for i, case in enumerate(root.iter("case"), 1):
        a, b = clean(case.findtext("a")), clean(case.findtext("b"))
        if not a:
            continue
        want = []
        for op in case.iter("op"):
            o = OPS.get(op.get("name", "").lower())
            value = clean(op.text).lower()
            args = (op.get("arg1", "").upper(), op.get("arg2", "").upper())
            if o and b and value in ("true", "false") and args in (("A", "B"), ("B", "A")):
                want.append(f"{o} {int(args[0] == 'B')} {op.get('arg3') or '-'} {int(value == 'true')};")
        yield f"{name}:{i}", a, b or a, "".join(want)


def from_cpp(path, name):
    # Commented-out tests are useful input too.
    text = re.sub(r"^\s*//", "", path.read_text(), flags=re.M)
    for i, body in enumerate(re.split(r"object::test<", text)[1:], 1):
        strings = re.findall(r'"(?:[^"\\]|\\.)*"(?:\s*"(?:[^"\\]|\\.)*")*', body)
        geoms = []
        for s in strings:
            s = clean("".join(re.findall(r'"((?:[^"\\]|\\.)*)"', s)))
            if WKT.match(s) and s not in geoms:
                geoms.append(s)
        for j, (a, b) in enumerate(combinations(geoms[:6], 2) if len(geoms) > 1 else [(g, g) for g in geoms], 1):
            yield f"{name}:{i}.{j}", a, b, ""


def main(roots):
    seen = set()
    for root in map(Path, roots):
        tag = root.name.split("-")[0]
        files = sorted(root.rglob("*.xml")) + sorted(root.glob("tests/unit/operation/relateng/*.cpp"))
        for path in files:
            name = f"{tag}/{path.parent.name}/{path.stem}"
            for case in (from_xml if path.suffix == ".xml" else from_cpp)(path, name):
                if case[1:] not in seen:
                    seen.add(case[1:])
                    print("\t".join(case))


main(sys.argv[1:])
