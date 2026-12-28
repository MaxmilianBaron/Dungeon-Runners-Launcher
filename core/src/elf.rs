//! Validate the runtime before installation. Only inspect the tables needed
//! for each ABI. Offsets in the file need not be naturally aligned.

fn bytes(data: &[u8], at: u64, size: u64) -> Option<&[u8]> {
    let end = at.checked_add(size)?;
    data.get(usize::try_from(at).ok()?..usize::try_from(end).ok()?)
}

fn half(data: &[u8], at: usize) -> Option<u16> {
    Some(u16::from_le_bytes(data.get(at..at + 2)?.try_into().ok()?))
}
fn word(data: &[u8], at: usize) -> Option<u32> {
    Some(u32::from_le_bytes(data.get(at..at + 4)?.try_into().ok()?))
}
fn long(data: &[u8], at: usize) -> Option<u64> {
    Some(u64::from_le_bytes(data.get(at..at + 8)?.try_into().ok()?))
}

fn section<'a>(data: &'a [u8], header: &[u8]) -> Option<&'a [u8]> {
    bytes(data, word(header, 16)?.into(), word(header, 20)?.into())
}

/// Only an undefined function import selects the Wine i386 clock ABI.
/// A suffix of an exported wrapper or a name in a string table is insufficient.
pub fn arm_clock(data: &[u8]) -> bool {
    clock(data).is_some()
}

fn clock(data: &[u8]) -> Option<()> {
    if data.len() < 52
        || !data.starts_with(b"\x7fELF\x01\x01")
        || half(data, 18)? != 40
        || half(data, 46)? != 40
    {
        return None;
    }
    let start = word(data, 32)?;
    if start < 52 {
        return None;
    }
    let table = bytes(data, start.into(), u64::from(half(data, 48)?) * 40)?;
    let mut dynsym = table
        .as_chunks::<40>()
        .0
        .iter()
        .filter(|h| word(*h, 4) == Some(11));
    let syms = dynsym.next()?;
    if dynsym.next().is_some() || word(syms, 36)? != 16 {
        return None;
    }
    let names = bytes(table, u64::from(word(syms, 24)?) * 40, 40)?;
    if word(names, 4)? != 3 {
        return None;
    }
    let strings = section(data, names)?;
    let (symbols, remainder) = section(data, syms)?.as_chunks::<16>();
    if !remainder.is_empty() {
        return None;
    }
    let mut found = false;
    for symbol in symbols {
        if half(symbol, 14)? != 0 || symbol[12] & 15 != 2 {
            continue;
        }
        let name = strings.get(word(symbol, 0)? as usize..)?;
        let end = name.iter().position(|&b| b == 0)?;
        match &name[..end] {
            b"clock_gettime" => found = true,
            b"__clock_gettime64" => return None,
            _ => {}
        }
    }
    found.then_some(())
}

/// All loadable ELF64 segments must support 16 KiB Android pages.
pub fn large_pages(data: &[u8]) -> bool {
    segments(data).is_some()
}

fn segments(data: &[u8]) -> Option<()> {
    if data.len() < 64 || !data.starts_with(b"\x7fELF\x02\x01") || half(data, 54)? != 56 {
        return None;
    }
    let start = long(data, 32)?;
    if start < 64 {
        return None;
    }
    let table = bytes(data, start, u64::from(half(data, 56)?) * 56)?;
    let mut load = false;
    for entry in table.as_chunks::<56>().0 {
        if word(entry, 0)? != 1 {
            continue;
        }
        let address = long(entry, 16)?;
        let offset = long(entry, 8)?;
        let disk = long(entry, 32)?;
        let memory = long(entry, 40)?;
        let alignment = long(entry, 48)?;
        if alignment < 16384
            || !alignment.is_power_of_two()
            || (offset ^ address) & (alignment - 1) != 0
            || disk > memory
        {
            return None;
        }
        bytes(data, offset, disk)?;
        load = true;
    }
    load.then_some(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn reject_overflows_and_short_headers() {
        for n in 0..=64 {
            assert!(!arm_clock(&[0; 64][..n]));
            assert!(!large_pages(&[0; 64][..n]));
        }
        assert!(bytes(&[0; 8], u64::MAX, 9).is_none());
    }

    #[test]
    fn check_every_load_and_file_extent() {
        let mut file = [0u8; 176];
        file[..6].copy_from_slice(b"\x7fELF\x02\x01");
        file[32] = 64;
        file[54] = 56;
        file[56] = 2;
        for base in [64, 120] {
            file[base] = 1;
            file[base + 49] = 64;
        }
        assert!(large_pages(&file));
        file[169] = 16;
        assert!(!large_pages(&file));
        file[169] = 64;
        file[152] = 177;
        file[160] = 177;
        assert!(!large_pages(&file));
        file[32..40].fill(255);
        assert!(!large_pages(&file));
    }
}
