#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.11"
# dependencies = ["mcp>=2.4,<3", "shapely>=2.2,<3"]
#
# [tool.uv]
# no-binary-package = ["shapely"]
# ///
"""An MCP server for shapes: GEOS 3.15.1 makes them, rattle-geo repairs them and answers questions about them.

Shapely is built from source on the GEOS that `geos-config` names (set GEOS_CONFIG if it isn't on the PATH).
RATTLE_GEO_CMD is the command that starts the cli of rattle-geo, for example
`ssh -o BatchMode=yes -o RemoteCommand=none -o RequestTTY=no HOST rattle-geo-mcp/cli`. The server adds `run` or `repair`. See server/README.md.
"""

import os
import shlex
import struct
import subprocess
import sys
import threading
from typing import Literal, NotRequired, TypedDict, get_args

import numpy
import shapely
from mcp.server import MCPServer
from mcp.server.mcpserver.exceptions import ToolError

GEOS = (3, 15, 1)
if shapely.geos_version != GEOS:
    sys.exit(f"server: Shapely uses GEOS {shapely.geos_version}, and this server needs {GEOS}: see server/README.md")

MOST_VERTICES = 1_000_000  # of one shape
MOST_SHAPES = 1_000
MOST_WKT = 2_000  # characters that `show` gives
MOST_WKT_VERTICES = 1_000  # a larger shape isn't written as WKT at all
TIMEOUT = int(os.environ.get("RATTLE_GEO_TIMEOUT", "60"))  # seconds for one call of rattle-geo

# The order of the answers of `cli run`, as in parity/oracle.c: each predicate, the matrix, 10 patterns; then B with A.
Predicate = Literal["intersects", "disjoint", "equals", "touches", "crosses", "within", "contains", "overlaps", "covers", "coveredBy"]
PREDICATES = get_args(Predicate)
RESULTS = 42
MATRIX = 16
# The status words of `cli repair`, after 0 for a repair.
REFUSALS = {
    1: "a coordinate is NaN or infinite",
    2: "GEOS has no repair for it either",
    3: "GEOS may have to move its points, which rattle-geo doesn't do",
    4: "it is not well formed",
    5: "a coordinate is too close to zero or too large: below 1e-100 or above 1e100",
}

mcp = MCPServer(
    "rattle-geo",
    instructions="Keep shapes under names with `put`, then change them with GEOS (buffer, cut, split, dissolve) "
    "or rattle-geo (repair), and ask rattle-geo about them (test, relate). Coordinates are in the plane: distances are in the units of the data.",
)
shapes: dict[str, shapely.Geometry] = {}
storing = threading.Lock()  # tools run on threads


class Shape(TypedDict):
    name: str
    type: str
    vertices: int
    area: float
    length: float
    box: list[float] | None
    valid: str
    wkt: str
    by: NotRequired[str]


class Answer(TypedDict):
    answer: bool
    by: str


class Matrix(TypedDict):
    matrix: str
    by: str


def get(name: str) -> shapely.Geometry:
    shape = shapes.get(name)
    if shape is None:
        raise ToolError(f"no shape is called {name!r}; the names are {sorted(shapes) or 'none yet'}")
    return shape


def keep(name: str, shape: shapely.Geometry, by: str) -> Shape:
    if not name:
        raise ToolError("give the result a name")
    if shapely.get_num_coordinates(shape) > MOST_VERTICES:
        raise ToolError(f"a shape may have at most {MOST_VERTICES} vertices")
    described = describe(name, shape)  # first, so that a failure stores nothing
    with storing:
        if name not in shapes and len(shapes) >= MOST_SHAPES:
            raise ToolError(f"at most {MOST_SHAPES} shapes: remove one first")
        shapes[name] = shape
    return described | {"by": by}


def describe(name: str, shape: shapely.Geometry) -> Shape:
    vertices = int(shapely.get_num_coordinates(shape))
    if vertices <= MOST_WKT_VERTICES:
        wkt = shape.wkt
        wkt = wkt if len(wkt) <= MOST_WKT else wkt[:MOST_WKT] + " ..."
    else:
        wkt = f"not shown: {vertices} vertices"
    try:
        valid = shapely.is_valid_reason(shape)
    except shapely.errors.ShapelyError as error:  # for some coordinates near 1e155
        valid = f"GEOS can't tell: {error}"
    return {
        "name": name,
        "type": shape.geom_type,
        "vertices": vertices,
        "area": shape.area,
        "length": shape.length,
        "box": None if shape.is_empty else [float(v) for v in shape.bounds],
        "valid": valid,
        "wkt": wkt,
    }


def geos(operation, *args, **kwargs) -> shapely.Geometry:
    try:
        shape = operation(*args, **kwargs)
    except shapely.errors.ShapelyError as error:
        raise ToolError(f"GEOS has no result: {error}") from None
    if shape is None:  # for a distance that is NaN
        raise ToolError("GEOS has no result")
    return shape


@mcp.tool()
def put(name: str, wkt: str) -> Shape:
    """Keep a shape, given as WKT, under a name. Z and M values are dropped."""
    try:
        shape = shapely.force_2d(shapely.from_wkt(wkt))
    except shapely.errors.ShapelyError as error:
        raise ToolError(f"this is no WKT: {error}") from None
    return keep(name, shape, "WKT")


@mcp.tool()
def show(name: str) -> Shape:
    """Type, vertices, area, length, box, validity and WKT of a shape."""
    return describe(name, get(name))


@mcp.tool()
def names() -> list[str]:
    """The names of the shapes of this session."""
    return sorted(shapes)


@mcp.tool()
def remove(name: str) -> str:
    """Forget a shape."""
    get(name)
    shapes.pop(name, None)
    return f"removed {name}"


@mcp.tool()
def buffer(name: str, distance: float, to: str) -> Shape:
    """The area within a distance of a shape. A negative distance shrinks an area. Round ends and corners."""
    return keep(to, geos(shapely.buffer, get(name), distance), "GEOS 3.15.1 buffer")


@mcp.tool()
def cut(a: str, b: str, keep_part: Literal["inside", "outside"], to: str) -> Shape:
    """The part of A inside B (intersection), or outside B (difference)."""
    operation = shapely.intersection if keep_part == "inside" else shapely.difference
    return keep(to, geos(operation, get(a), get(b)), f"GEOS 3.15.1 {operation.__name__}")


@mcp.tool()
def split(a: str, by: str, to: str) -> Shape:
    """All pieces of a line or an area, cut by another shape. The result is a collection."""
    return keep(to, geos(shapely.split, get(a), get(by)), "GEOS 3.15.1 split")


@mcp.tool()
def dissolve(of: list[str], to: str) -> Shape:
    """One shape that covers all the shapes named: shared borders and overlaps go away."""
    if not of:
        raise ToolError("name a minimum of one shape")
    return keep(to, geos(shapely.union_all, [get(name) for name in of]), "GEOS 3.15.1 union")


# ---- Repairs and questions, which go to rattle-geo


def words(shape: shapely.Geometry) -> list[int]:
    """A shape in the format of parity/oracle.c: the type and a count, then the members or rings."""
    kind = int(shapely.get_type_id(shape))
    if kind > 7:
        raise ToolError(f"rattle-geo has no {shape.geom_type}")
    if kind <= 2:
        return [kind, 1, *ring(shape)]
    if kind == 3:
        out = [3, 1 + len(shape.interiors), *ring(shape.exterior)]
        for hole in shape.interiors:
            out += ring(hole)
        return out
    out = [kind, len(shape.geoms)]
    for member in shape.geoms:
        out += words(member)
    return out


def ring(shape: shapely.Geometry) -> list[int]:
    xy = shapely.get_coordinates(shape)
    return [len(xy), *xy.astype("<f8").view("<u8").ravel().tolist()]


def geometry(data: bytes) -> shapely.Geometry:
    """The shape that `words` gives as these bytes."""
    ints, floats = numpy.frombuffer(data, "<u8"), numpy.frombuffer(data, "<f8")
    at = 0

    def take() -> int:
        nonlocal at
        at += 1
        return int(ints[at - 1])

    def part() -> shapely.Geometry:
        nonlocal at
        kind, count = take(), take()
        if kind > 3:
            members = numpy.array([part() for _ in range(count)], dtype=object)
            # Not the classes, such as shapely.MultiPoint: those refuse an empty member.
            return (shapely.multipoints, shapely.multilinestrings, shapely.multipolygons, shapely.geometrycollections)[kind - 4](members)
        rings = []
        for _ in range(count):
            size = 2 * take()
            rings.append(floats[at : at + size].reshape(-1, 2))
            at += size
        if kind == 3:
            return shapely.Polygon(rings[0], rings[1:])
        return (shapely.Point, shapely.LineString, shapely.LinearRing)[kind](*([rings[0]] if len(rings[0]) else []))

    return part()


def call(mode: Literal["run", "repair"], a: list[int], b: list[int]) -> bytes:
    command = os.environ.get("RATTLE_GEO_CMD")
    if not command:
        raise ToolError("RATTLE_GEO_CMD isn't set, so rattle-geo can't be asked: see server/README.md")
    case = a + b
    data = struct.pack(f"<{len(case) + 1}Q", len(case), *case)
    try:
        done = subprocess.run([*shlex.split(command), mode], input=data, capture_output=True, timeout=TIMEOUT)
    except subprocess.TimeoutExpired:
        raise ToolError(f"rattle-geo gave no answer within {TIMEOUT} seconds") from None
    except OSError as error:
        raise ToolError(f"rattle-geo can't be started: {error}") from None
    if done.returncode != 0:
        last = done.stderr.decode(errors="replace").strip().splitlines()[-1:] or ["no message"]
        raise ToolError(f"rattle-geo failed with exit code {done.returncode}: {last[0][:300]}")
    return done.stdout


# An older cli, or a RATTLE_GEO_CMD that still ends in `run`, answers a repair as if it were a question.
UNREADABLE = "rattle-geo gave an answer of the wrong size: run server/install.sh again, and end RATTLE_GEO_CMD with the program"
NO_ANSWER = "rattle-geo has no answer: a shape is not well formed, or the answer depends on a NaN or infinity"
# A case has two shapes, so a repair sends POINT EMPTY as the second. Its answer: status 0, 3 words, and itself.
NOTHING = [0, 1, 0]
TRAILER = struct.pack("<5Q", 0, len(NOTHING), *NOTHING)


@mcp.tool()
def repair(name: str, to: str) -> Shape:
    """A valid shape made from an invalid one by rattle-geo, with the linework rule of GEOS. A valid shape stays the same."""
    out = call("repair", words(get(name)), NOTHING)
    if len(out) < 16 + len(TRAILER) or not out.endswith(TRAILER):
        raise ToolError(UNREADABLE)
    status, size = struct.unpack_from("<2Q", out)
    if len(out) != 16 + 8 * size + len(TRAILER):
        raise ToolError(UNREADABLE)
    if status != 0:
        raise ToolError(f"rattle-geo doesn't repair {name!r}: {REFUSALS.get(status, f'status {status}')}")
    return keep(to, geometry(out[16 : -len(TRAILER)]), "rattle-geo repair")


def ask(a: str, b: str) -> tuple[int, ...]:
    out = call("run", words(get(a)), words(get(b)))
    if len(out) != 4 * RESULTS:
        raise ToolError(UNREADABLE)
    return struct.unpack(f"<{RESULTS}I", out)


@mcp.tool()
def test(predicate: Predicate, a: str, b: str) -> Answer:
    """Whether the predicate holds for A and B, from rattle-geo. `within` asks whether A is within B."""
    code = ask(a, b)[PREDICATES.index(predicate)]
    if code not in (0, 1):
        raise ToolError(NO_ANSWER)
    return {"answer": bool(code), "by": "rattle-geo"}


@mcp.tool()
def relate(a: str, b: str) -> Matrix:
    """The intersection matrix of A and B, from rattle-geo, as nine symbols: F, 0, 1 or 2."""
    code = ask(a, b)[len(PREDICATES)]
    if code < MATRIX:
        raise ToolError(NO_ANSWER)
    code -= MATRIX
    cells = [(code >> 2 * (8 - i)) & 3 for i in range(9)]
    return {"matrix": "".join("F012"[cell] for cell in cells), "by": "rattle-geo"}


if __name__ == "__main__":
    mcp.run()
