//! The smallest one: makes a square and two points with a `Builder`, and asks if each point is in the square.

use geometry::geom::{Builder, Geom, Kind};
use relate::engine::{Predicate, test};

fn shape(kind: Kind, vertices: &[(f64, f64)]) -> Geom {
    let mut to = Builder::new();
    to.begin(kind);
    to.ring();
    for &(x, y) in vertices {
        to.vertex(x, y);
    }
    to.end();
    to.finish().expect("a good shape")
}

fn main() {
    // A polygon's last vertex repeats its first.
    let square = shape(Kind::Polygon, &[(0.0, 0.0), (4.0, 0.0), (4.0, 4.0), (0.0, 4.0), (0.0, 0.0)]);
    let inside = shape(Kind::Point, &[(1.0, 1.0)]);
    let border = shape(Kind::Point, &[(4.0, 2.0)]);

    assert!(test(Predicate::Within, &inside, &square) == Ok(true));
    assert!(test(Predicate::Within, &border, &square) == Ok(false)); // the border is not "within"
    assert!(test(Predicate::CoveredBy, &border, &square) == Ok(true)); // but it is "covered by"
    println!("all good");
}
