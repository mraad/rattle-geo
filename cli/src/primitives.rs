//! `cli primitives`: answers the cases that parity/primitives.cpp describes.

use robust::{Meeting, NonFinite, Point, Real, Side, is_ccw, meeting, orientation};
use std::io::{Read, Write};

const ERROR: u64 = 9;

fn bits(value: Real) -> u64 {
    let word = value.to_bits();
    // A NaN's sign and payload aren't determined.
    if word & 0x7FFF_FFFF_FFFF_FFFF > 0x7FF0_0000_0000_0000 { 0x7FF8_0000_0000_0000 } else { word }
}

fn answer(p: [f64; 8]) -> [u64; 8] {
    let [p1, p2] = [Point::new(p[0], p[1]), Point::new(p[2], p[3])];
    let [q1, q2] = [Point::new(p[4], p[5]), Point::new(p[6], p[7])];
    let side = match orientation(p1, p2, q1) {
        Ok(Side::Right) => u64::MAX,
        Ok(Side::Straight) => 0,
        Ok(Side::Left) => 1,
        Err(NonFinite) => ERROR,
    };
    let ccw = match is_ccw(&[p[0], p[2], p[4], p[6], p[0]], &[p[1], p[3], p[5], p[7], p[1]]) {
        Ok(ccw) => ccw as u64,
        Err(NonFinite) => ERROR,
    };
    let (kind, points) = match meeting(p1, p2, q1, q2) {
        Ok(Meeting::Apart) => (0, [0; 4]),
        Ok(Meeting::Touch(at)) => (1, [bits(at.x), bits(at.y), 0, 0]),
        Ok(Meeting::Proper(at)) => (2, [bits(at.x), bits(at.y), 0, 0]),
        Ok(Meeting::Overlap(a, b)) => (3, [bits(a.x), bits(a.y), bits(b.x), bits(b.y)]),
        Err(NonFinite) => (ERROR, [0; 4]),
    };
    [side, ccw, kind, points[0], points[1], points[2], points[3], 0]
}

pub fn run() {
    let mut input = Vec::new();
    std::io::stdin().read_to_end(&mut input).expect("cannot read the cases");
    let mut output = Vec::with_capacity(input.len());
    for case in input.chunks_exact(64) {
        let mut p = [0.0; 8];
        for (i, word) in case.chunks_exact(8).enumerate() {
            p[i] = f64::from_bits(u64::from_le_bytes(word.try_into().unwrap()));
        }
        for word in answer(p) {
            output.extend_from_slice(&word.to_le_bytes());
        }
    }
    std::io::stdout().write_all(&output).expect("cannot write the results");
}
