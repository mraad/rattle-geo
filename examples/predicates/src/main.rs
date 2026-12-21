//! Asks how a few shapes relate to a park with a pond.

use geometry::geom::Error;
use relate::engine::{Predicate, relate, relate_pattern, test};
use shapes::{line, point, polygon, rectangle};

const PREDICATES: [(&str, Predicate); 10] = [
    ("intersects", Predicate::Intersects),
    ("disjoint", Predicate::Disjoint),
    ("equals", Predicate::Equals),
    ("touches", Predicate::Touches),
    ("crosses", Predicate::Crosses),
    ("within", Predicate::Within),
    ("contains", Predicate::Contains),
    ("overlaps", Predicate::Overlaps),
    ("covers", Predicate::Covers),
    ("covered by", Predicate::CoveredBy),
];

fn main() {
    let park = polygon(&[
        &[(0.0, 0.0), (10.0, 0.0), (10.0, 10.0), (0.0, 10.0), (0.0, 0.0)],
        &[(4.0, 4.0), (6.0, 4.0), (6.0, 6.0), (4.0, 6.0), (4.0, 4.0)],
    ])
    .expect("the park is a polygon with a hole");
    let others = [
        ("playground", rectangle((1.0, 1.0), (3.0, 3.0))),
        ("garden next door", rectangle((10.0, 0.0), (15.0, 10.0))),
        ("building site", rectangle((8.0, 8.0), (12.0, 12.0))),
        ("footpath", line(&[(-2.0, 2.0), (12.0, 2.0)])),
        ("duck in the pond", point(5.0, 5.0)),
        ("gate", point(0.0, 5.0)),
    ];

    for (name, other) in &others {
        let other = other.as_ref().expect("a good shape");
        // Each call can fail, for example if a coordinate that matters is infinite.
        let found: Vec<&str> = PREDICATES
            .iter()
            .filter(|&&(_, predicate)| test(predicate, other, &park).expect("an answer"))
            .map(|&(word, _)| word)
            .collect();
        // The matrix has the interior, boundary and exterior of the shape as rows, and those of the park as columns.
        let cells = relate(other, &park).expect("a matrix").cells();
        let matrix: String = cells.iter().map(|&dim| ['F', '0', '1', '2'][dim as usize]).collect();
        println!("{name}: {} ({matrix})", found.join(", "));

        // A pattern asks for some of the cells. In this one the interiors stay apart and the boundaries meet.
        let only_touches = relate_pattern(other, &park, b"F***T****").expect("a good pattern");
        assert!(!only_touches || found.contains(&"touches"));
    }

    // A shape that GEOS wouldn't take is an error, and not a wrong answer later.
    let open = polygon(&[&[(0.0, 0.0), (1.0, 0.0), (1.0, 1.0)]]);
    assert!(matches!(open, Err(Error::BadRing)));
    println!("a ring that isn't closed: {:?}", open.err());
}
