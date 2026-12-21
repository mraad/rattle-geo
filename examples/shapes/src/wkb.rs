//! Reads WKB, the binary form that most tools write: `ST_AsBinary`, `shapely.to_wkb`, GeoParquet. Only x and y.

use geometry::geom::{Builder, Geom, Kind};

/// How deep collections may nest. Each level takes some of the stack, and a file could ask for any number of them.
const DEEPEST: usize = 64;

/// Reads geometries that follow each other without anything in between.
pub struct Reader<'a> {
    bytes: &'a [u8],
    at: usize,
}

impl<'a> Reader<'a> {
    pub fn new(bytes: &'a [u8]) -> Reader<'a> {
        Reader { bytes, at: 0 }
    }

    pub fn is_done(&self) -> bool {
        self.at == self.bytes.len()
    }

    pub fn geometry(&mut self) -> Result<Geom, String> {
        let mut to = Builder::new();
        self.add(&mut to, 0)?;
        to.finish().map_err(|error| format!("a bad geometry before byte {}: {error:?}", self.at))
    }

    fn add(&mut self, to: &mut Builder, depth: usize) -> Result<(), String> {
        if depth > DEEPEST {
            return Err(format!("collections nest too deep at byte {}", self.at));
        }
        let is_little = match self.take(1)?[0] {
            0 => false,
            1 => true,
            _ => return Err(format!("no byte order at byte {}", self.at - 1)),
        };
        let code = self.number(is_little)?;
        let kind = match code {
            1 => Kind::Point,
            2 => Kind::Line,
            3 => Kind::Polygon,
            4 => Kind::MultiPoint,
            5 => Kind::MultiLine,
            6 => Kind::MultiPolygon,
            7 => Kind::Collection,
            _ => return Err(format!("type {code} isn't supported: it may have z, m or an SRID")),
        };
        to.begin(kind);
        match kind {
            Kind::Point => {
                let (x, y) = (self.coordinate(is_little)?, self.coordinate(is_little)?);
                to.ring();
                // This is how WKB says POINT EMPTY.
                if !(x.is_nan() && y.is_nan()) {
                    to.vertex(x, y);
                }
            }
            Kind::Line => self.ring(to, is_little)?,
            Kind::Polygon => {
                for _ in 0..self.number(is_little)? {
                    self.ring(to, is_little)?;
                }
            }
            _ => {
                for _ in 0..self.number(is_little)? {
                    self.add(to, depth + 1)?;
                }
            }
        }
        to.end();
        Ok(())
    }

    fn ring(&mut self, to: &mut Builder, is_little: bool) -> Result<(), String> {
        to.ring();
        for _ in 0..self.number(is_little)? {
            let (x, y) = (self.coordinate(is_little)?, self.coordinate(is_little)?);
            to.vertex(x, y);
        }
        Ok(())
    }

    fn number(&mut self, is_little: bool) -> Result<u32, String> {
        Ok(self.word(4, is_little)? as u32)
    }

    fn coordinate(&mut self, is_little: bool) -> Result<f64, String> {
        Ok(f64::from_bits(self.word(8, is_little)?))
    }

    fn word(&mut self, length: usize, is_little: bool) -> Result<u64, String> {
        let bytes = self.take(length)?;
        let mut word = 0;
        for i in 0..length {
            word = word << 8 | bytes[if is_little { length - 1 - i } else { i }] as u64;
        }
        Ok(word)
    }

    fn take(&mut self, length: usize) -> Result<&'a [u8], String> {
        if self.bytes.len() - self.at < length {
            return Err("the bytes end within a geometry".to_string());
        }
        let bytes = &self.bytes[self.at..self.at + length];
        self.at += length;
        Ok(bytes)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    /// A collection with POINT (1 2), big endian, and LINESTRING (1 2, 1 -2), little endian.
    fn sample() -> Vec<u8> {
        let mut bytes = vec![1, 7, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 1];
        bytes.extend_from_slice(&1f64.to_bits().to_be_bytes());
        bytes.extend_from_slice(&2f64.to_bits().to_be_bytes());
        bytes.extend_from_slice(&[1, 2, 0, 0, 0, 2, 0, 0, 0]);
        for value in [1f64, 2.0, 1.0, -2.0] {
            bytes.extend_from_slice(&value.to_bits().to_le_bytes());
        }
        bytes
    }

    #[test]
    fn reads_both_byte_orders_and_nested_geometries() {
        let bytes = [sample(), sample()].concat();
        let mut reader = Reader::new(&bytes);
        for _ in 0..2 {
            let geom = reader.geometry().ok().expect("this is a collection");
            assert!(geom.elems.len() == 3 && geom.xs == [1.0, 1.0, 1.0] && geom.ys == [2.0, 2.0, -2.0]);
        }
        assert!(reader.is_done());
    }

    #[test]
    fn bad_bytes_are_an_error() {
        let bytes = sample();
        for length in 0..bytes.len() {
            assert!(Reader::new(&bytes[..length]).geometry().is_err());
        }
        // Collections in collections, without an end.
        assert!(Reader::new(&[1, 7, 0, 0, 0, 1, 0, 0, 0].repeat(1_000_000)).geometry().is_err());
        // A point with z, in the two ways of writing it.
        for code in [1001u32, 0x8000_0001] {
            let mut bytes = vec![1];
            bytes.extend_from_slice(&code.to_le_bytes());
            bytes.extend_from_slice(&[0; 24]);
            assert!(Reader::new(&bytes).geometry().is_err());
        }
    }
}
