//! `cli batch THREADS < cases > results`: the same results as without `batch`.

use crate::{ERROR, PATTERNS, PREDICATES, RESULTS, Words, bytes_of, code, geometry, matrix_code};
use batch::{Pair, Threads};
use std::io::{Read, Write};

pub fn run(threads: usize) {
    let threads = Threads::Exactly(threads);
    let mut input = Vec::new();
    std::io::stdin().read_to_end(&mut input).expect("cannot read the cases");
    let mut words = Words { bytes: &input, at: 0 };
    let mut cases = Vec::new();
    while words.at < input.len() {
        let end = words.next() as usize * 8 + words.at;
        let a = geometry(&mut words);
        cases.push((a, geometry(&mut words)));
        assert!(words.at == end, "a case has the wrong length");
    }
    // The cases that have two geometries, and the pairs both ways.
    let mut numbers = Vec::new();
    let mut ways: [Vec<Pair<'_>>; 2] = [Vec::new(), Vec::new()];
    for (number, case) in cases.iter().enumerate() {
        if let (Ok(a), Ok(b)) = case {
            numbers.push(number);
            ways[0].push((a, b));
            ways[1].push((b, a));
        }
    }
    let mut results = vec![ERROR; cases.len() * RESULTS];
    for (way, pairs) in ways.iter().enumerate() {
        let mut at = way * RESULTS / 2;
        let mut put = |answers: Vec<u32>| {
            for (&number, answer) in numbers.iter().zip(answers) {
                results[number * RESULTS + at] = answer;
            }
            at += 1;
        };
        for predicate in PREDICATES {
            put(batch::test(predicate, pairs, threads).into_iter().map(code).collect());
        }
        put(batch::relate(pairs, threads).into_iter().map(matrix_code).collect());
        for pattern in PATTERNS {
            put(batch::relate_pattern(pattern, pairs, threads).into_iter().map(code).collect());
        }
    }
    std::io::stdout().write_all(&bytes_of(&results)).expect("cannot write the results");
}
