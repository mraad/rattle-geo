//! Repair before a question: a polygon whose hole reaches out of its shell is invalid, and GEOS answers about it as
//! it is. `repair` makes it valid first, as `GEOSMakeValid` does: the part of the hole outside the shell becomes an
//! area of its own.

use geometry::geom::{Builder, Geom, Kind};
use relate::engine::{Predicate, test};
use repair::make::repair;
use repair::valid::is_valid;

fn main() {
    let mut to = Builder::new();
    to.begin(Kind::Polygon);
    for ring in [
        [(0.0, 0.0), (4.0, 0.0), (4.0, 4.0), (0.0, 4.0), (0.0, 0.0)],
        [(2.0, 1.0), (6.0, 1.0), (6.0, 3.0), (2.0, 3.0), (2.0, 1.0)],
    ] {
        to.ring();
        for (x, y) in ring {
            to.vertex(x, y);
        }
    }
    to.end();
    let shape: Geom = to.finish().expect("a shape");

    let mut to = Builder::new();
    to.begin(Kind::Point);
    to.ring();
    to.vertex(5.0, 2.0);
    to.end();
    let point = to.finish().expect("a point");

    let fixed = repair(&shape).expect("a repair");
    println!("valid before: {:?}, after: {:?}", is_valid(&shape), is_valid(&fixed));
    println!("parts after: {:?}", fixed.elems.iter().map(|elem| elem.kind).collect::<Vec<_>>());
    println!("(5 2) within before: {:?}, after: {:?}", test(Predicate::Within, &point, &shape), test(Predicate::Within, &point, &fixed));
}
