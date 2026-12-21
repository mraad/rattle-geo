//! Counts the points in each district. A prepared geometry keeps its index, which pays off with many questions about it.

use relate::engine::{Predicate, Prepared};
use shapes::{point, polygon, rectangle};

fn main() {
    let districts = [
        ("west", rectangle((0.0, 0.0), (10.0, 10.0))),
        ("east", rectangle((10.0, 0.0), (20.0, 10.0))),
        ("north", polygon(&[&[(0.0, 10.0), (20.0, 10.0), (20.0, 20.0), (15.0, 20.0), (15.0, 15.0), (0.0, 15.0), (0.0, 10.0)]])),
    ];
    // One point at each whole number, so many are on a border.
    let mut shops = Vec::new();
    for x in 0..21 {
        for y in 0..21 {
            shops.push(point(x as f64, y as f64).expect("a point"));
        }
    }

    for (name, district) in &districts {
        let district = district.as_ref().expect("a good district");
        let prepared = Prepared::new(district);
        let count = |predicate| shops.iter().filter(|&shop| prepared.test(predicate, shop).expect("an answer")).count();
        // `contains` leaves out the points on the border, and `covers` doesn't.
        let (inside, with_border) = (count(Predicate::Contains), count(Predicate::Covers));
        println!("{name}: {inside} of {} shops inside, {with_border} with its border", shops.len());
    }
}
