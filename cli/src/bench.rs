//! `cli bench OP [prepared | threads N]`: times one question on all pairs of standard input. See bench/bench.py, and
//! bench/threads.py for `threads`. `cli bench-repair` times `repair` on each invalid geometry of standard input
//! whose coordinates are finite and moderate, as `oracle bench-repair` does with GEOSMakeValid.

use crate::{PREDICATES, Words, code, geometry, matrix_code};
use batch::{Pair, Threads};
use geometry::geom::Geom;
use relate::engine::{self, Prepared};
use std::hint::black_box;
use std::io::Read;
use std::time::Instant;

const PASSES: usize = 12;
const WARM_UP: usize = 2;
const PASS_NANOS: u128 = 20_000_000;

pub fn run(op: usize, is_prepared: bool) {
    let mut input = Vec::new();
    std::io::stdin().read_to_end(&mut input).expect("cannot read the cases");
    let mut words = Words { bytes: &input, at: 0 };
    // Pairs in a row with the same A.
    let mut groups: Vec<(&[u8], Geom, Vec<Geom>)> = Vec::new();
    let mut pairs = 0usize;
    while words.at < input.len() {
        words.next();
        let start = words.at;
        let a = geometry(&mut words).ok().expect("a bad geometry");
        let bytes = &input[start..words.at];
        let b = geometry(&mut words).ok().expect("a bad geometry");
        match groups.last_mut() {
            Some((same, _, others)) if *same == bytes => others.push(b),
            _ => groups.push((bytes, a, vec![b])),
        }
        pairs += 1;
    }

    let pass = || {
        let mut sum = 0u64;
        for (_, a, others) in &groups {
            let prepared = is_prepared.then(|| Prepared::new(black_box(a)));
            for b in others {
                let (a, b) = (black_box(a), black_box(b));
                let result = match (&prepared, PREDICATES.get(op)) {
                    (None, Some(&predicate)) => code(engine::test(predicate, a, b)),
                    (None, None) => matrix_code(engine::relate(a, b)),
                    (Some(a), Some(&predicate)) => code(a.test(predicate, b)),
                    (Some(a), None) => matrix_code(a.relate(b)),
                };
                sum = sum.wrapping_mul(31).wrapping_add(result as u64);
            }
        }
        sum
    };
    time(pass, pairs);
}

/// Each pass is one batch, so it also starts the threads.
pub fn run_batch(op: usize, threads: usize) {
    let mut input = Vec::new();
    std::io::stdin().read_to_end(&mut input).expect("cannot read the cases");
    let mut words = Words { bytes: &input, at: 0 };
    let mut geoms = Vec::new();
    while words.at < input.len() {
        words.next();
        let a = geometry(&mut words).ok().expect("a bad geometry");
        geoms.push((a, geometry(&mut words).ok().expect("a bad geometry")));
    }
    let threads = Threads::AtMost(threads);
    let pairs: Vec<Pair<'_>> = geoms.iter().map(|(a, b)| (a, b)).collect();
    let add = |sum: u64, result: u32| sum.wrapping_mul(31).wrapping_add(result as u64);
    let pass = || match PREDICATES.get(op) {
        Some(&predicate) => batch::test(predicate, black_box(&pairs), threads).into_iter().map(code).fold(0, add),
        None => batch::relate(black_box(&pairs), threads).into_iter().map(matrix_code).fold(0, add),
    };
    time(pass, pairs.len());
}

/// Writes the nanoseconds for a pair in each pass, and then the checksum.
fn time(pass: impl Fn() -> u64, pairs: usize) {
    let start = Instant::now();
    let sum = pass();
    let repeat = (PASS_NANOS / start.elapsed().as_nanos().max(1)).max(1);
    let mut times = Vec::new();
    for _ in 0..PASSES {
        let start = Instant::now();
        for _ in 0..repeat {
            assert!(black_box(pass()) == sum, "a result changed");
        }
        times.push(start.elapsed().as_nanos() as f64 / (repeat as usize * pairs) as f64);
    }
    for time in &times[WARM_UP..] {
        println!("{time}");
    }
    println!("{sum}");
}

/// GEOSGetNumGeometries: the direct members, or 1 for what has none.
fn parts_of(geom: &Geom) -> u64 {
    use geometry::geom::Kind;
    if matches!(geom.elems[0].kind, Kind::Point | Kind::Line | Kind::LinearRing | Kind::Polygon) {
        return 1;
    }
    let (mut parts, mut member) = (0, 1);
    while member < geom.elems[0].end {
        parts += 1;
        member = geom.elems[member].end;
    }
    parts
}

pub fn run_repair() {
    use repair::error::is_moderate;
    let mut input = Vec::new();
    std::io::stdin().read_to_end(&mut input).expect("cannot read the cases");
    let mut words = Words { bytes: &input, at: 0 };
    let mut shapes = Vec::new();
    while words.at < input.len() {
        words.next();
        for _ in 0..2 {
            let Ok(geom) = geometry(&mut words) else { continue };
            let points: Vec<robust::Point> = geom.xs.iter().zip(&geom.ys).map(|(&x, &y)| robust::Point::new(x, y)).collect();
            if geom.is_finite && is_moderate(&points) && repair::valid::is_valid(&geom) == Ok(false) {
                shapes.push(geom);
            }
        }
    }
    let pass = || {
        let mut sum = 0u64;
        for geom in &shapes {
            let parts = match repair::make::repair(black_box(geom)) {
                Ok(fixed) => parts_of(&fixed),
                Err(_) => 0,
            };
            sum = sum.wrapping_mul(31).wrapping_add(parts);
        }
        sum
    };
    eprintln!("{} shapes", shapes.len());
    time(pass, shapes.len());
}
