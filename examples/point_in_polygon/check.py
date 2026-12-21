"""Compares the hits of point_in_polygon with GEOS, and with the zone that the data gives for each point.

    uv run --with shapely examples/point_in_polygon/check.py FOLDER

FOLDER has the files of prepare.py and hits.csv. GEOS gets the same bytes and finds its polygons itself, with its own index.
Writes answers.csv, with a line for each point, and fails if a hit differs.
"""
import csv
import sys
from pathlib import Path

import shapely


def geometries(path):
    data, at, found = path.read_bytes(), 0, []
    while at < len(data):
        # GEOS reads one geometry and ignores what follows it, so it has to say how long it was.
        geometry = shapely.from_wkb(data[at:at + length(data, at)])
        at += length(data, at)
        found.append(geometry)
    return found


def length(data, at):
    """Of a WKB geometry in bytes."""
    order = "little" if data[at] else "big"
    number = lambda place: int.from_bytes(data[place:place + 4], order)
    kind, end = number(at + 1), at + 5
    if kind == 1:
        return 21
    count, end = number(end), end + 4
    if kind == 2:
        return end + 16 * count - at
    for _ in range(count):
        end += 4 + 16 * number(end) if kind == 3 else length(data, end)
    return end - at


def main(folder):
    folder = Path(folder)
    rows = {name: list(csv.reader(open(folder / f"{name}.csv"))) for name in ("polygons", "points")}
    polygons, points = (geometries(folder / f"{name}.wkb") for name in ("polygons", "points"))
    assert len(polygons) == len(rows["polygons"]) and len(points) == len(rows["points"])
    ours = {(int(point), int(polygon)) for point, polygon in csv.reader(open(folder / "hits.csv"))}
    geos = set(zip(*shapely.STRtree(polygons).query(points, predicate="intersects").tolist()))

    zones = {"rattle": [set() for _ in points], "geos": [set() for _ in points]}
    ids = [[] for _ in points]
    for name, hits in ("rattle", ours), ("geos", geos):
        for point, polygon in sorted(hits):
            zones[name][point].add(rows["polygons"][polygon][1])
            if name == "rattle":
                ids[point].append(rows["polygons"][polygon][0])
    labels = [label for _, label in rows["points"]]
    # A point on a border has several zones, and its label is one of them.
    is_labeled = [label in found if label else not found for label, found in zip(labels, zones["rattle"])]
    with open(folder / "answers.csv", "w", newline="") as file:
        out = csv.writer(file)
        out.writerow(["point", "lon", "lat", "polygons", "zone_rattle", "zone_geos", "zone_in_data", "same_as_geos", "same_as_data"])
        different = {point for point, _ in ours ^ geos}
        for row, point in enumerate(points):
            out.writerow([rows["points"][row][0], point.x, point.y, " ".join(ids[row]), " ".join(sorted(zones["rattle"][row])),
                          " ".join(sorted(zones["geos"][row])), labels[row], row not in different, is_labeled[row]])

    print(f"GEOS {shapely.geos_version_string}: {len(points):,} points, {len(polygons):,} polygons")
    print(f"in one polygon: {sum(len(found) == 1 for found in ids):,}, in several: {sum(len(found) > 1 for found in ids):,}, "
          f"in none: {sum(not found for found in ids):,}")
    print(f"hits: {len(ours):,} from Rattle, {len(geos):,} from GEOS, {len(ours ^ geos):,} that only one of them has")
    print(f"zones in the data: {sum(is_labeled):,} points agree, {len(points) - sum(is_labeled):,} don't")
    for point, polygon in sorted(ours ^ geos)[:10]:
        print("only", "Rattle" if (point, polygon) in ours else "GEOS", "has", points[point].wkt, "in polygon", rows["polygons"][polygon])
    sys.exit(bool(ours ^ geos))


if len(sys.argv) != 2:
    sys.exit(__doc__)
main(sys.argv[1])
