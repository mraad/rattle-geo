# An MCP server for rattle-geo

An MCP server lets a chat, such as Claude Code, use tools. This one keeps shapes under names for a session. GEOS 3.15.1 makes shapes
(buffer, cut, split, dissolve). rattle-geo repairs them, and answers questions about them (the predicates and the matrix).

```
chat <-> server.py (any computer, Python) --+-- Shapely on GEOS 3.15.1: put, show, buffer, cut, split, dissolve
                                            +-- RATTLE_GEO_CMD, such as ssh to x86-64 Linux: repair, test, relate
```

The library still doesn't link GEOS: the server is a separate program, outside the Bazel build. Each result says who made it.
Results of GEOS aren't proved.

## Tools

| Tool | Does | By |
|---|---|---|
| `put(name, wkt)` | Keeps a shape. Z and M values are dropped. | Shapely |
| `show(name)` | Type, vertices, area, length, box, validity and WKT: up to 2,000 characters, and none above 1,000 vertices | Shapely |
| `names()`, `remove(name)` | Lists or forgets the shapes of the session | |
| `buffer(name, distance, to)` | The area within a distance. A negative one shrinks an area. | GEOS `buffer` |
| `cut(a, b, keep_part, to)` | The part of A `inside` B, or `outside` it | GEOS `intersection`, `difference` |
| `split(a, by, to)` | All pieces of A, cut by another shape | GEOS `split` |
| `dissolve(of, to)` | One shape for all the shapes named | GEOS `union` |
| `repair(name, to)` | A valid shape, by the linework rule of GEOS. A valid one stays the same. | rattle-geo |
| `test(predicate, a, b)` | One of the ten predicates; `within` asks whether A is within B | rattle-geo |
| `relate(a, b)` | The intersection matrix, as nine symbols | rattle-geo |

Distances are in the units of the data. For metres, the coordinates have to be in metres too.

## Setup

1. Install [uv](https://docs.astral.sh/uv/) and GEOS 3.15.1. On a Mac: `brew install uv geos`.
2. On a machine with Rattle, build the program that repairs and answers. It goes to `~/rattle-geo-mcp/cli`, since `on.sh` replaces `~/rattle-work/geo`.
   Don't run it where one of your own jobs uses that folder. Run it again after an update of this repository.
   ```
   server/install.sh HOST
   ```
3. Add the server to Claude Code. Put your own paths and machine in it.
   ```
   claude mcp add rattle-geo \
     -e GEOS_CONFIG=/opt/homebrew/bin/geos-config \
     -e "RATTLE_GEO_CMD=ssh -o BatchMode=yes -o RemoteCommand=none -o RequestTTY=no -o ControlMaster=auto -o ControlPath=~/.ssh/rattle-geo-%h -o ControlPersist=10m HOST rattle-geo-mcp/cli" \
     -- uv run -q --script /path/to/rattle-geo/server/server.py
   ```
   The `Control` options keep one connection open for 10 minutes. Without them, each repair or question opens a new one.
4. Start Claude Code again. The first start builds Shapely on your GEOS, which took about 20 seconds.

The server stops at once if Shapely doesn't use GEOS 3.15.1. Without `RATTLE_GEO_CMD`, the GEOS tools work, and `repair`, `test` and
`relate` give an error. They never fall back to GEOS.

| Variable | Default | Effect |
|---|---|---|
| `GEOS_CONFIG` | `geos-config` on the PATH | The GEOS that Shapely is built on |
| `RATTLE_GEO_CMD` | none | The command that starts `cli`. The server adds `run` or `repair`, and gives the shapes on standard input. |
| `RATTLE_GEO_TIMEOUT` | `60` | Seconds for one repair or question |

## A session

The shapes are made by GEOS, and repaired and questioned by rattle-geo on another machine. These calls went over stdio,
with the answers from another machine, and `server/test_server.py` checks the same steps. Areas are rounded here:

```
put pipe       LINESTRING (0 0, 3000 0)
put cable      LINESTRING (2800 300, 5000 300)
buffer pipe 500 -> pipe_zone      Polygon, area 3780361       by GEOS 3.15.1 buffer
buffer cable 500 -> cable_zone    Polygon, area 2980361       by GEOS 3.15.1 buffer
dissolve [pipe_zone, cable_zone] -> zones    Polygon, area 6036649    by GEOS 3.15.1 union
put block      POLYGON ((1000 -2000, 4000 -2000, 4000 2000, 1000 2000, 1000 -2000))
cut zones block inside -> in_block           Polygon, area 3256288    by GEOS 3.15.1 intersection
put well       POINT (2000 100)
test covers in_block well         true        by rattle-geo
```

### Repair

Two squares that overlap make an invalid multipolygon. The linework rule of GEOS turns the overlap into a gap:

```
put parcels    MULTIPOLYGON (((0 0, 6 0, 6 6, 0 6, 0 0)), ((4 4, 10 4, 10 10, 4 10, 4 4)))
                                  valid: Self-intersection[4 6]
put tree       POINT (5 5)
test contains parcels tree        true        by rattle-geo
repair parcels -> fixed           MultiPolygon, area 64, valid    by rattle-geo repair
test contains fixed tree          false       by rattle-geo
relate fixed tree                 FF2FF10F2   by rattle-geo
```

The tree is in the overlap, so it is outside the repaired shape. To keep the overlap, dissolve the two squares as two shapes instead.

rattle-geo doesn't repair every shape that GEOS does. Then `repair` gives an error with the reason, and keeps nothing:

| Reason | What to do |
|---|---|
| A coordinate is NaN or infinite | Correct the input |
| GEOS has no repair for it either | Correct the input |
| GEOS may have to move its points | Repair it in another program, and look at the result |
| It is not well formed | Correct the input |
| A coordinate is below 1e-100 or above 1e100 | Change the unit |

[known.md](../parity/known.md) has the details. The `valid` field of each shape comes from GEOS, which can also say what is wrong and where.

## Tests

```
parity/run.sh --self-test      # builds build/oracle
server/test_server.py
```

Without `RATTLE_GEO_CMD`, the tests use `build/oracle`, which repairs and answers like `cli` but with GEOS, and never refuses a repair because points may have to move. So they check the server,
and the bytes of each shape against those of the oracle. Set `RATTLE_GEO_CMD` to check rattle-geo too.

## Limits

- **A question over ssh took 0.29 seconds with one open connection, and 1.1 seconds with a new one,** from a Mac to a Linux machine on 2026-12-20.
  That is the time of the network, not of rattle-geo, and it changes with the network. That machine refused new connections when
  the tests opened many quickly, so keep the `Control` options.
- **One pair for each question.** For thousands of points, use the library: [the guide](../docs/GUIDE.md#4-ask-many-questions).
- **No files, no reprojection, no maps.** Shapes come in as WKT and stay in memory until the server stops.
- **At most 1,000 shapes, and 1,000,000 vertices in one.**
- **The server trusts its user.** It runs `RATTLE_GEO_CMD` as it is set, and it has no login.
