//! Finds the polygons that each point is in: `point_in_polygon POLYGONS.wkb POINTS.wkb > hits.csv`
//!
//! Both files are WKB geometries, one after the other. Each line of output has the place of a point in its file and that of
//! a polygon in the other, both from 0. A point on a border is in each polygon with that border. docs/GUIDE.md has an example.

use geometry::geom::Geom;
use index::tree::Tree;
use relate::engine::{Error, Predicate, Prepared};
use shapes::wkb::Reader;
use std::io::Write;
use std::time::Instant;

fn read(path: &str) -> Vec<Geom> {
    let bytes = std::fs::read(path).expect("cannot read a file");
    let mut reader = Reader::new(&bytes);
    let mut geoms = Vec::new();
    while !reader.is_done() {
        let geom = reader.geometry().expect("not a WKB geometry");
        assert!(geom.is_finite, "geometry {} isn't finite", geoms.len());
        geoms.push(geom);
    }
    geoms
}

fn main() {
    let (Some(polygons), Some(points)) = (std::env::args().nth(1), std::env::args().nth(2)) else {
        panic!("point_in_polygon POLYGONS.wkb POINTS.wkb");
    };
    let start = Instant::now();
    let (polygons, points) = (read(&polygons), read(&points));
    let is_read = start.elapsed();

    // The tree finds the polygons whose box has the point, and each prepared polygon keeps an index of its own edges.
    let tree = Tree::new(&polygons, |polygon| polygon.elems[0].envelope);
    let prepared: Vec<Prepared<'_>> = polygons.iter().map(Prepared::new).collect();
    let mut lines = Vec::new();
    let mut hits = 0;
    for (row, point) in points.iter().enumerate() {
        let mut found = Vec::new();
        tree.near(&point.elems[0].envelope, &mut |at| -> Result<bool, Error> {
            if prepared[at].test(Predicate::Intersects, point)? {
                found.push(at);
            }
            Ok(true)
        })
        .expect("finite shapes always have an answer");
        found.sort_unstable();
        hits += found.len();
        for at in found {
            writeln!(lines, "{row},{at}").expect("memory takes a line");
        }
    }
    let is_found = start.elapsed();
    std::io::stdout().write_all(&lines).expect("cannot write the hits");
    eprintln!(
        "{} points, {} polygons, {hits} hits. Reading: {} ms. Finding: {} ms.",
        points.len(),
        polygons.len(),
        is_read.as_millis(),
        (is_found - is_read).as_millis()
    );
}
