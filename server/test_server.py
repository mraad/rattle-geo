#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.11"
# dependencies = ["mcp>=2.4,<3", "shapely>=2.2,<3"]
#
# [tool.uv]
# no-binary-package = ["shapely"]
# ///
"""Tests of the server. They need build/oracle, from `parity/run.sh --self-test`.

The oracle answers like `cli run` and `cli repair`, but with GEOS: so these tests check the server, not rattle-geo.
Set RATTLE_GEO_CMD to ask rattle-geo itself.
"""

import asyncio
import os
import shlex
import struct
import subprocess
import sys
import time
import unittest
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from unittest import mock

HERE = Path(__file__).resolve().parent
ORACLE = HERE.parent / "build" / "oracle"
os.environ.setdefault("RATTLE_GEO_CMD", shlex.join([str(ORACLE)]))
sys.path.insert(0, str(HERE))
import server  # noqa: E402
from mcp import Client  # noqa: E402
from mcp.server.mcpserver.exceptions import ToolError  # noqa: E402

SQUARE = "POLYGON ((0 0, 4 0, 4 4, 0 4, 0 0))"
SHAPES = [
    "POINT (1 1)", "POINT EMPTY", "LINESTRING (0 0, 1 1)", "LINESTRING EMPTY", "LINEARRING (0 0, 1 0, 1 1, 0 0)",
    SQUARE, "POLYGON EMPTY", "POLYGON ((0 0, 9 0, 9 9, 0 9, 0 0), (1 1, 2 1, 2 2, 1 1))", "MULTIPOINT ((1 2), EMPTY)",
    "MULTILINESTRING ((0 0, 1 1), (2 2, 3 3))", "MULTIPOLYGON (((0 0, 1 0, 1 1, 0 0)), EMPTY)",
    "GEOMETRYCOLLECTION (POINT (1 1), GEOMETRYCOLLECTION (LINESTRING (0 0, nan 1)), POLYGON EMPTY)",
    "GEOMETRYCOLLECTION EMPTY", "MULTIPOINT EMPTY", "MULTILINESTRING ((0 0, 1 1), EMPTY)", "MULTIPOLYGON EMPTY",
]


class Server(unittest.TestCase):
    def setUp(self):
        server.shapes.clear()

    def test_shapes_have_the_bytes_of_the_oracle(self):
        for wkt in SHAPES:
            server.put("a", wkt)
            server.put("b", SQUARE)
            words = server.words(server.shapes["a"])
            case = words + server.words(server.shapes["b"])
            ours = struct.pack(f"<{len(case) + 1}Q", len(case), *case)
            theirs = subprocess.run([ORACLE, "read"], input=f"x\t{wkt}\t{SQUARE}\n".encode(), capture_output=True).stdout
            self.assertEqual(ours, theirs, wkt)
            self.assertEqual(server.words(server.geometry(struct.pack(f"<{len(words)}Q", *words))), words, wkt)

    def test_the_operators(self):
        server.put("pipe", "LINESTRING (0 0, 3000 0)")
        server.put("other", "LINESTRING (2800 300, 5000 300)")
        self.assertEqual(server.buffer("pipe", 500, "zone")["type"], "Polygon")
        server.buffer("other", 500, "zone2")
        joined = server.dissolve(["zone", "zone2"], "zones")
        self.assertEqual((joined["type"], joined["valid"], joined["by"]), ("Polygon", "Valid Geometry", "GEOS 3.15.1 union"))
        server.put("area", "POLYGON ((1000 -2000, 4000 -2000, 4000 2000, 1000 2000, 1000 -2000))")
        inside = server.cut("zones", "area", "inside", "in")
        outside = server.cut("zones", "area", "outside", "out")
        self.assertAlmostEqual(inside["area"] + outside["area"], joined["area"], places=3)
        server.put("square", SQUARE)
        server.put("line", "LINESTRING (2 -1, 2 5)")
        self.assertEqual(len(server.shapes[server.split("square", "line", "halves")["name"]].geoms), 2)
        server.put("bowtie", "POLYGON ((0 0, 4 4, 4 0, 0 4, 0 0))")
        fixed = server.repair("bowtie", "fixed")
        self.assertEqual((fixed["type"], fixed["valid"], fixed["area"], fixed["by"]), ("MultiPolygon", "Valid Geometry", 8.0, "rattle-geo repair"))
        self.assertEqual(server.names(), sorted(server.shapes))

    def test_questions(self):
        server.put("square", SQUARE)
        server.put("inside", "POINT (1 1)")
        server.put("border", "POINT (4 2)")
        self.assertEqual(server.test("within", "inside", "square"), {"answer": True, "by": "rattle-geo"})
        self.assertFalse(server.test("within", "border", "square")["answer"])
        self.assertTrue(server.test("coveredBy", "border", "square")["answer"])
        self.assertTrue(server.test("covers", "square", "border")["answer"])
        server.put("pipe", "LINESTRING (0 0, 3000 0)")
        server.buffer("pipe", 500, "zone")
        server.put("well", "POINT (2000 100)")
        self.assertTrue(server.test("covers", "zone", "well")["answer"])
        self.assertEqual(server.relate("inside", "square")["matrix"], "0FFFFF212")
        self.assertEqual(server.relate("square", "border")["matrix"], "FF20F1FF2")

    def test_repair_changes_the_answer(self):
        # The example of server/README.md and docs/GUIDE.md: the overlap of two squares becomes a gap.
        server.put("parcels", "MULTIPOLYGON (((0 0, 6 0, 6 6, 0 6, 0 0)), ((4 4, 10 4, 10 10, 4 10, 4 4)))")
        server.put("tree", "POINT (5 5)")
        self.assertEqual(server.show("parcels")["valid"], "Self-intersection[4 6]")
        self.assertTrue(server.test("contains", "parcels", "tree")["answer"])
        fixed = server.repair("parcels", "fixed")
        self.assertEqual((fixed["type"], fixed["area"], fixed["valid"]), ("MultiPolygon", 64.0, "Valid Geometry"))
        self.assertFalse(server.test("contains", "fixed", "tree")["answer"])
        self.assertEqual(server.relate("fixed", "tree")["matrix"], "FF2FF10F2")

    def test_repairs_are_those_of_geos(self):
        for wkt in [
            *(wkt for wkt in SHAPES if "nan" not in wkt),
            "POLYGON ((0 0, 9 0, 9 9, 0 9, 0 0), (5 5, 12 5, 12 7, 5 7, 5 5))",  # the hole goes out
            "POLYGON ((0 0, 10 0, 10 10, 0 10, 0 0), (2 2, 4 2, 4 4, 2 4, 2 2), (4 2, 6 2, 6 4, 4 4, 4 2))",  # two holes share an edge
            "POLYGON ((0 0, 2 0, 1 0, 0 0))",  # only a line is left
            "POLYGON ((0 0, 4 0, 4 4, 4 6, 4 4, 0 4, 0 0))",  # an area and a line
            "GEOMETRYCOLLECTION (POLYGON ((0.1 0.1, 4.3 4.7, 4.3 0.1, 0.1 4.7, 0.1 0.1)), POINT (1 1))",
        ]:
            server.put("a", wkt)
            before = server.words(server.shapes["a"])
            server.repair("a", "fixed")
            want = server.shapely.make_valid(server.shapes["a"], method="linework")
            self.assertEqual(server.words(server.shapes["fixed"].normalize()), server.words(want.normalize()), wkt)
            self.assertEqual(server.words(server.shapes["a"]), before)

    def test_a_refused_repair_changes_nothing(self):
        server.put("kept", SQUARE)
        for wkt, why in [("LINESTRING (0 0, nan 1)", "NaN or infinite"), ("POLYGON ((0 0, 1e101 1e101, 1e101 0, 0 1e101, 0 0))", "too large")]:
            server.put("odd", wkt)
            with self.assertRaisesRegex(ToolError, why):
                server.repair("odd", "kept")
        self.assertEqual(server.show("kept")["area"], 16.0)

    def test_a_buffer_without_a_result_changes_nothing(self):
        server.put("square", SQUARE)
        with self.assertRaisesRegex(ToolError, "no result"):
            server.buffer("square", float("nan"), "square")
        self.assertEqual(server.show("square")["area"], 16.0)

    def test_the_limit_holds_for_calls_at_once(self):
        class Slow(dict):
            def __len__(self):  # time for the other calls between the check and the store
                size = super().__len__()
                time.sleep(0.02)
                return size

        with mock.patch.multiple(server, shapes=Slow(), MOST_SHAPES=3):
            with ThreadPoolExecutor(8) as pool:
                calls = [pool.submit(server.put, f"p{i}", "POINT (1 1)") for i in range(8)]
            self.assertEqual(sum(call.exception() is None for call in calls), 3)
            self.assertEqual(len(server.shapes), 3)

    def test_errors(self):
        for call in (lambda: server.show("nothing"), lambda: server.put("x", "POLYGON ((0 0"),
                     lambda: server.dissolve([], "x"), lambda: server.put("", "POINT (1 1)")):
            self.assertRaises(ToolError, call)
        server.put("square", SQUARE)
        with mock.patch.dict(os.environ, RATTLE_GEO_CMD="/no/such/program"):
            with self.assertRaisesRegex(ToolError, "can't be started"):
                server.test("intersects", "square", "square")
            with self.assertRaisesRegex(ToolError, "can't be started"):
                server.repair("square", "x")
        # 42 answers that are all errors, as rattle-geo gives for a coordinate that is NaN
        errors = shlex.join([sys.executable, "-c", "import sys; sys.stdout.buffer.write(bytes([2, 0, 0, 0]) * 42)"])
        with mock.patch.dict(os.environ, RATTLE_GEO_CMD=errors):
            with self.assertRaisesRegex(ToolError, "no answer"):
                server.test("intersects", "square", "square")
            with self.assertRaisesRegex(ToolError, "no answer"):
                server.relate("square", "square")
            # An older cli answers a repair with these too.
            with self.assertRaisesRegex(ToolError, "wrong size"):
                server.repair("square", "x")
        with mock.patch.dict(os.environ, RATTLE_GEO_CMD="false"):
            with self.assertRaisesRegex(ToolError, "failed with exit code 1"):
                server.relate("square", "square")
        self.assertNotIn("x", server.shapes)

    def test_over_mcp(self):
        async def session():
            async with Client(server.mcp) as client:
                tools = {tool.name for tool in (await client.list_tools()).tools}
                self.assertEqual(tools, {"put", "show", "names", "remove", "buffer", "cut", "split", "dissolve", "repair", "test", "relate"})
                await client.call_tool("put", {"name": "square", "wkt": SQUARE})
                await client.call_tool("put", {"name": "point", "wkt": "POINT (1 1)"})
                answer = await client.call_tool("test", {"predicate": "within", "a": "point", "b": "square"})
                self.assertFalse(answer.is_error)
                self.assertEqual(answer.structured_content, {"answer": True, "by": "rattle-geo"})
                missing = await client.call_tool("show", {"name": "nothing"})
                self.assertTrue(missing.is_error)
        asyncio.run(session())


if __name__ == "__main__":
    unittest.main()
