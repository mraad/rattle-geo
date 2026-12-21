//! Makes geometries from lists of coordinates, or from WKB. The library itself reads no format, so this is how shapes get in.

pub mod wkb;

use geometry::geom::{Builder, Error, Geom, Kind};

pub type Vertex = (f64, f64);

pub fn point(x: f64, y: f64) -> Result<Geom, Error> {
    simple(Kind::Point, &[&[(x, y)]])
}

pub fn line(vertices: &[Vertex]) -> Result<Geom, Error> {
    simple(Kind::Line, &[vertices])
}

/// The shell comes first, and then the holes. The first vertex of a ring is also its last one.
pub fn polygon(rings: &[&[Vertex]]) -> Result<Geom, Error> {
    simple(Kind::Polygon, rings)
}

/// From one corner to the opposite one.
pub fn rectangle((left, bottom): Vertex, (right, top): Vertex) -> Result<Geom, Error> {
    polygon(&[&[(left, bottom), (right, bottom), (right, top), (left, top), (left, bottom)]])
}

/// A multipolygon or a collection nests: `begin`, then each member with its own `begin` and `end`, then `end`.
fn simple(kind: Kind, rings: &[&[Vertex]]) -> Result<Geom, Error> {
    let mut to = Builder::new();
    to.begin(kind);
    for ring in rings {
        to.ring();
        for &(x, y) in *ring {
            to.vertex(x, y);
        }
    }
    to.end();
    to.finish()
}
