//! Answers parity cases: `cli run < cases > results`. parity/oracle.c describes both formats.
//!
//! `cli batch THREADS` gives the same results, but asks each question about all cases at once.
//! `cli primitives` does the same for orientation and segment intersection.
//! `cli valid` writes two words for each case: whether A and B are valid, or 2 for an error.
//! `cli repair` writes the repair of A and then of B: a status word, a count of words, and then the geometry in the
//! words of a case, if the status is 0. parity/oracle.c has the status codes.

mod bench;
mod many;
mod primitives;

use geometry::geom::{Builder, Error, Geom, Kind};
use relate::engine::{self, Predicate, Prepared};
use rules::Matrix;
use std::io::{Read, Write};

const RESULTS: usize = 42;
const ERROR: u32 = 2;
const MATRIX: u32 = 16;

// The same order as in parity/oracle.c.
const PREDICATES: [Predicate; 10] = [
    Predicate::Intersects,
    Predicate::Disjoint,
    Predicate::Equals,
    Predicate::Touches,
    Predicate::Crosses,
    Predicate::Within,
    Predicate::Contains,
    Predicate::Overlaps,
    Predicate::Covers,
    Predicate::CoveredBy,
];
const PATTERNS: [&[u8]; 10] = [
    b"T*F**F***",
    b"FF*FF****",
    b"T********",
    b"0********",
    b"212101212",
    b"T*T***T**",
    b"F***T****",
    b"T*F",
    b"T*F**F**X",
    b"t*f**f***",
];

struct Words<'a> {
    bytes: &'a [u8],
    at: usize,
}

impl<'a> Words<'a> {
    fn next(&mut self) -> u64 {
        let mut word = 0u64;
        for i in 0..8 {
            word |= (self.bytes[self.at + i] as u64) << (8 * i);
        }
        self.at += 8;
        word
    }
}

fn kind(code: u64) -> Kind {
    match code {
        0 => Kind::Point,
        1 => Kind::Line,
        2 => Kind::LinearRing,
        3 => Kind::Polygon,
        4 => Kind::MultiPoint,
        5 => Kind::MultiLine,
        6 => Kind::MultiPolygon,
        7 => Kind::Collection,
        _ => panic!("unknown geometry type"),
    }
}

fn add(words: &mut Words<'_>, to: &mut Builder) {
    let code = words.next();
    let parts = words.next();
    to.begin(kind(code));
    for _ in 0..parts {
        if code > 3 {
            add(words, to);
            continue;
        }
        to.ring();
        for _ in 0..words.next() {
            let x = f64::from_bits(words.next());
            let y = f64::from_bits(words.next());
            to.vertex(x, y);
        }
    }
    to.end();
}

fn geometry(words: &mut Words<'_>) -> Result<Geom, Error> {
    let mut builder = Builder::new();
    add(words, &mut builder);
    builder.finish()
}

fn code(result: Result<bool, engine::Error>) -> u32 {
    match result {
        Ok(answer) => answer as u32,
        Err(engine::Error::Fault) => panic!("this is a fault in the library"),
        Err(_) => ERROR,
    }
}

fn matrix_code(result: Result<Matrix, engine::Error>) -> u32 {
    match result {
        Ok(m) => MATRIX + m.cells().iter().fold(0, |code, &dim| 4 * code + dim as u32),
        Err(error) => code(Err(error)),
    }
}

fn answer(a: &Result<Geom, Error>, b: &Result<Geom, Error>) -> [u32; RESULTS] {
    let (Ok(a), Ok(b)) = (a, b) else {
        return [ERROR; RESULTS];
    };
    let mut results = [0; RESULTS];
    for (half, (a, b)) in results.chunks_exact_mut(RESULTS / 2).zip([(a, b), (b, a)]) {
        let prepared = Prepared::new(a);
        for (to, predicate) in half.iter_mut().zip(PREDICATES) {
            *to = code(engine::test(predicate, a, b));
            assert!(*to == code(prepared.test(predicate, b)), "a prepared geometry gives another answer");
        }
        half[PREDICATES.len()] = matrix_code(engine::relate(a, b));
        assert!(half[PREDICATES.len()] == matrix_code(prepared.relate(b)), "a prepared geometry gives another matrix");
        for (to, pattern) in half[PREDICATES.len() + 1..].iter_mut().zip(PATTERNS) {
            *to = code(engine::relate_pattern(a, b, pattern));
            assert!(*to == code(prepared.relate_pattern(b, pattern)), "a prepared geometry matches otherwise");
        }
    }
    results
}

fn valid_code(geom: &Result<Geom, Error>) -> u32 {
    match geom.as_ref().map(repair::valid::is_valid) {
        Ok(Ok(answer)) => answer as u32,
        Ok(Err(repair::error::Error::Fault)) => panic!("this is a fault in the library"),
        _ => ERROR,
    }
}

fn code_of(kind: Kind) -> u64 {
    match kind {
        Kind::Point => 0,
        Kind::Line => 1,
        Kind::LinearRing => 2,
        Kind::Polygon => 3,
        Kind::MultiPoint => 4,
        Kind::MultiLine => 5,
        Kind::MultiPolygon => 6,
        Kind::Collection => 7,
    }
}

/// The element `at` in the words of a case, as `add` reads them.
fn encode(geom: &Geom, at: usize, to: &mut Vec<u64>) {
    let elem = geom.elems[at];
    to.push(code_of(elem.kind));
    if (elem.kind as u8) <= (Kind::Polygon as u8) {
        to.push(elem.rings as u64);
        for ring in &geom.rings[elem.first_ring..elem.first_ring + elem.rings] {
            to.push(ring.len as u64);
            for i in ring.first..ring.first + ring.len {
                to.push(geom.xs[i].to_bits());
                to.push(geom.ys[i].to_bits());
            }
        }
        return;
    }
    let mut members = Vec::new();
    let mut member = at + 1;
    while member < elem.end {
        members.push(member);
        member = geom.elems[member].end;
    }
    to.push(members.len() as u64);
    for member in members {
        encode(geom, member, to);
    }
}

/// The status and the words of a repair, as parity/oracle.c reads them.
fn repaired(geom: &Result<Geom, Error>) -> Vec<u8> {
    use repair::error::Error as Why;
    let (status, mut words) = match geom.as_ref().map(repair::make::repair) {
        Ok(Ok(fixed)) => {
            let mut words = Vec::new();
            encode(&fixed, 0, &mut words);
            (0, words)
        }
        Ok(Err(Why::NonFinite)) => (1, Vec::new()),
        Ok(Err(Why::Throws)) => (2, Vec::new()),
        Ok(Err(Why::Unsettled)) => (3, Vec::new()),
        Ok(Err(Why::Rounding)) => (5, Vec::new()),
        Ok(Err(Why::Fault)) => panic!("this is a fault in the library"),
        Err(_) => (4, Vec::new()),
    };
    words.splice(0..0, [status, words.len() as u64]);
    words.iter().flat_map(|word| word.to_le_bytes()).collect()
}

fn bytes_of(results: &[u32]) -> Vec<u8> {
    results.iter().flat_map(|result| result.to_le_bytes()).collect()
}

/// The case at which the self-test asks for a panic, from `PLANT=crash:N`.
fn planted() -> Option<u64> {
    let plant = std::env::var("PLANT").ok()?;
    plant.strip_prefix("crash:")?.parse().ok()
}

fn main() {
    if std::env::args().nth(1).as_deref() == Some("primitives") {
        return primitives::run();
    }
    if std::env::args().nth(1).as_deref() == Some("bench-repair") {
        return bench::run_repair();
    }
    if std::env::args().nth(1).as_deref() == Some("bench") {
        let op = std::env::args().nth(2).and_then(|op| op.parse().ok());
        let op = op.expect("cli bench OP [prepared | threads N]");
        return match std::env::args().nth(3).as_deref() {
            None => bench::run(op, false),
            Some("prepared") => bench::run(op, true),
            Some("threads") => {
                let threads = std::env::args().nth(4).and_then(|threads| threads.parse().ok());
                bench::run_batch(op, threads.expect("how many threads?"))
            }
            Some(_) => panic!("cli bench OP [prepared | threads N]"),
        };
    }
    if std::env::args().nth(1).as_deref() == Some("batch") {
        let threads = std::env::args().nth(2).and_then(|threads| threads.parse().ok());
        return many::run(threads.expect("cli batch THREADS"));
    }
    let mode = std::env::args().nth(1);
    let mut input = Vec::new();
    std::io::stdin().read_to_end(&mut input).expect("cannot read the cases");
    let planted = planted();
    let mut words = Words { bytes: &input, at: 0 };
    let mut case = 0u64;
    let mut output = std::io::stdout();
    while words.at < input.len() {
        let end = words.next() as usize * 8 + words.at;
        let a = geometry(&mut words);
        let b = geometry(&mut words);
        assert!(words.at == end, "a case has the wrong length");
        if planted == Some(case) {
            panic!("planted");
        }
        let bytes = match mode.as_deref() {
            Some("valid") => bytes_of(&[valid_code(&a), valid_code(&b)]),
            Some("repair") => [repaired(&a), repaired(&b)].concat(),
            _ => bytes_of(&answer(&a, &b)),
        };
        // Each case at once, so that a crash leaves the results of those before it.
        output.write_all(&bytes).expect("cannot write a result");
        output.flush().expect("cannot write a result");
        case += 1;
    }
}
