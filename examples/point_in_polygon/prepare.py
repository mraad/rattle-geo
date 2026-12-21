"""Writes the input of point_in_polygon from GeoParquet files.

    uv run --with pyarrow examples/point_in_polygon/prepare.py POLYGONS POINTS TO [COUNT [SEED]]

POLYGONS and POINTS are each a .parquet file or a folder of them, with WKB in the column `Shape`. COUNT takes that many points
at random. TO gets polygons.wkb and points.wkb, and polygons.csv and points.csv with the OBJECTID and TZID of each row.
"""
import csv
import random
import sys
from pathlib import Path

import pyarrow.parquet as pq


def main(polygons, points, to, count=None, seed=1):
    to = Path(to)
    to.mkdir(parents=True, exist_ok=True)
    for name, path in ("polygons", polygons), ("points", points):
        table = pq.read_table(path, columns=["OBJECTID", "TZID", "Shape"]).sort_by("OBJECTID")
        if name == "points" and count:
            table = table.take(sorted(random.Random(int(seed)).sample(range(len(table)), int(count))))
        (to / f"{name}.wkb").write_bytes(b"".join(table["Shape"].to_pylist()))
        with open(to / f"{name}.csv", "w", newline="") as file:
            csv.writer(file).writerows(zip(table["OBJECTID"].to_pylist(), table["TZID"].to_pylist()))
        print(f"{name}: {len(table):,}")


if not 4 <= len(sys.argv) <= 6:
    sys.exit(__doc__)
main(*sys.argv[1:])
