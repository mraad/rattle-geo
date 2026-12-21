//! Asks one question about many pairs, on many threads. The answers are the same as from one call at a time.

use batch::{Pair, Threads};
use geometry::geom::Geom;
use relate::engine::{Predicate, test};
use shapes::{Vertex, polygon};
use std::time::Instant;

/// A strip with this many teeth on top.
fn saw(teeth: usize, x: f64, y: f64) -> Geom {
    let mut shell: Vec<Vertex> = vec![(x, y), (x + teeth as f64, y)];
    for tooth in (0..teeth).rev() {
        shell.push((x + tooth as f64 + 0.5, y + 2.0));
        shell.push((x + tooth as f64, y + 1.0));
    }
    shell.push((x, y));
    polygon(&[&shell]).expect("a saw is a polygon")
}

fn main() {
    // Each saw is a little above the last one: some pairs meet, and some don't.
    let saws: Vec<Geom> = (0..4000).map(|i| saw(200, 0.25, (i % 7) as f64)).collect();
    let pairs: Vec<Pair<'_>> = saws.iter().zip(&saws[1..]).collect();

    let start = Instant::now();
    let one_by_one: Vec<_> = pairs.iter().map(|&(a, b)| test(Predicate::Overlaps, a, b)).collect();
    let alone = start.elapsed();

    // At most 8 threads: a small batch gets fewer.
    let start = Instant::now();
    let together = batch::test(Predicate::Overlaps, &pairs, Threads::AtMost(8));
    let many = start.elapsed();

    assert!(one_by_one == together);
    let count = together.iter().filter(|&&answer| answer == Ok(true)).count();
    println!("{count} of {} pairs overlap", pairs.len());
    // The times change from run to run, so they aren't part of the output.
    eprintln!("one by one: {} us, as a batch: {} us", alone.as_micros(), many.as_micros());
}
