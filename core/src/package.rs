//! Checked access to the decompressed v3 game index. Names and data stay borrowed.
//! One pass over the fixed headers provides all group ranges and the string table.
pub const GROUPS: usize = 21;
pub const FIRST: usize = GROUPS * 4;
pub const STRIDE: usize = 44;
pub const MAX_BYTES: usize = 8 * 1024 * 1024;

#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct Range {
    pub offset: u32,
    pub count: u32,
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct Record {
    pub key: u32,
    pub row: u32,
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct Chunk {
    pub checksum: u32,
    pub stored: u32,
    pub offset: u32,
    pub decoded: u32,
    pub compressed: u32,
}

#[inline]
fn word(buf: &[u8], at: usize) -> Option<u32> {
    Some(u32::from_le_bytes(*buf.get(at..)?.first_chunk::<4>()?))
}

pub fn hash(key: &[u8]) -> u32 {
    key.iter().fold(2_166_136_261, |acc, b| {
        (acc ^ u32::from(b.to_ascii_lowercase())).wrapping_mul(16_777_619)
    })
}

pub fn directory(data: &[u8], ranges: &mut [Range; GROUPS]) -> Option<u32> {
    if !(FIRST + 4..=MAX_BYTES).contains(&data.len()) {
        return None;
    }
    let mut row = FIRST;
    for (i, range) in ranges.iter_mut().enumerate() {
        let count = word(data, i * 4)?;
        if count > 100_000 {
            return None;
        }
        *range = Range {
            offset: row as u32,
            count,
        };
        row += count as usize * STRIDE;
        if row > data.len() - 4 {
            return None;
        }
    }
    let strings = row + 4;
    (word(data, row)? as usize == data.len() - strings).then_some(strings as u32)
}

fn entry(data: &[u8], strings: u32, row: u32) -> Option<&[u8]> {
    let at = row as usize;
    let end = (strings as usize).checked_sub(4)?;
    if at < FIRST
        || at > end
        || end - at < STRIDE
        || !(at - FIRST).is_multiple_of(STRIDE)
        || strings as usize > data.len()
    {
        return None;
    }
    data.get(at..at + STRIDE)
}

pub fn name(data: &[u8], strings: u32, row: u32) -> Option<&[u8]> {
    let pos = word(entry(data, strings, row)?, 0)?;
    let bytes = data.get(strings as usize..)?.get(pos as usize..)?;
    let end = bytes.iter().take(256).position(|&b| b == 0)?;
    bytes.get(..end).filter(|s| !s.is_empty())
}

pub fn fill(data: &[u8], strings: u32, range: Range, output: &mut [Record]) -> Option<usize> {
    if output.len() < range.count as usize || range.count > 100_000 {
        return None;
    }
    let mut written = 0;
    for i in 0..range.count {
        let row = range.offset.checked_add(i * STRIDE as u32)?;
        if let Some(key) = name(data, strings, row) {
            *output.get_mut(written)? = Record {
                key: hash(key),
                row,
            };
            written += 1;
        }
    }
    Some(written)
}

/// A hash alone cannot disambiguate aliases or collisions.
pub fn find(
    data: &[u8],
    strings: u32,
    records: &[Record],
    key: u32,
    expected: &[u8],
) -> Option<u32> {
    let mut lo = 0;
    let mut hi = records.len();
    while lo < hi {
        let mid = lo + (hi - lo) / 2;
        if records.get(mid)?.key < key {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    let mut found = None;
    for r in records.get(lo..)? {
        if r.key != key {
            break;
        }
        if !expected.is_empty() && !name(data, strings, r.row)?.eq_ignore_ascii_case(expected) {
            continue;
        }
        if found.is_some() {
            return None;
        }
        found = Some(r.row);
    }
    found
}

pub fn location(data: &[u8], strings: u32, row: u32) -> Option<u32> {
    word(entry(data, strings, row)?, 12)
}

pub fn chunk(data: &[u8], strings: u32, row: u32, extent: u32, limit: u32) -> Option<Chunk> {
    let r = entry(data, strings, row)?;
    let c = Chunk {
        checksum: word(r, 4)?,
        stored: word(r, 8)?,
        offset: word(r, 12)?,
        decoded: word(r, 16)?,
        compressed: word(r, 20)?,
    };
    if c.offset < 16
        || c.stored == 0
        || c.stored > extent.checked_sub(c.offset)?
        || c.stored > limit
        || c.decoded == 0
        || c.decoded > limit
        || limit > 16 * 1024 * 1024
        || c.compressed > 1
        || (c.compressed == 0 && c.stored != c.decoded)
    {
        return None;
    }
    Some(c)
}

#[cfg(test)]
mod tests {
    use super::*;
    fn sample() -> [u8; 136] {
        let mut bytes = [0u8; 136];
        bytes[8] = 1;
        bytes[92] = 16;
        bytes[96] = 16;
        bytes[100] = 16;
        bytes[128] = 4;
        bytes[132..].copy_from_slice(b"ABC\0");
        bytes
    }
    #[test]
    fn bounded_and_unambiguous() {
        let mut b = sample();
        let mut groups = [Range::default(); 21];
        let strings = directory(&b, &mut groups).unwrap();
        let mut out = [Record::default(); 1];
        assert_eq!(fill(&b, strings, groups[2], &mut out), Some(1));
        assert_eq!(find(&b, strings, &out, hash(b"abc"), b"Abc"), Some(84));
        assert_eq!(find(&b, strings, &[out[0]; 2], hash(b"abc"), b""), None);
        assert!(chunk(&b, strings, 84, 32, 16).is_some());
        assert!(chunk(&b, strings, 84, 31, 16).is_none());
        assert!(chunk(&b, strings, 84, 32, 15).is_none());
        for pos in [0, 83, 85, 128, u32::MAX] {
            assert!(name(&b, strings, pos).is_none());
            assert!(location(&b, strings, pos).is_none());
        }
        for len in 0..b.len() {
            assert!(directory(&b[..len], &mut groups).is_none());
        }
        b[135] = b'x';
        assert_eq!(name(&b, strings, 84), None);
        b[..4].fill(0xff);
        assert_eq!(directory(&b, &mut groups), None);
    }
}
