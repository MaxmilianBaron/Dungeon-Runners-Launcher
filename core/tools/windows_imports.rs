//! Read the launcher's PE32 import table without loading the executable.
//! Each line is a DLL and a symbol. Policy stays in windows-xp-imports.json.
use std::{env, fs, io};

struct Image<'a>(&'a [u8]);
impl<'a> Image<'a> {
    fn u16(&self, pos: usize) -> Option<usize> {
        Some(u16::from_le_bytes(self.0.get(pos..pos.checked_add(2)?)?.try_into().ok()?) as usize)
    }
    fn u32(&self, pos: usize) -> Option<usize> {
        Some(u32::from_le_bytes(self.0.get(pos..pos.checked_add(4)?)?.try_into().ok()?) as usize)
    }
    fn name(&self, pos: usize) -> Option<&'a str> {
        let bytes = self.0.get(pos..)?;
        let end = bytes.iter().take(512).position(|&b| b == 0)?;
        if end == 0 || !bytes[..end].iter().all(|b| (32..=126).contains(b)) {
            return None;
        }
        std::str::from_utf8(&bytes[..end]).ok()
    }

    fn imports(&self) -> Option<Vec<(String, String)>> {
        if self.u16(0)? != 0x5a4d {
            return None;
        }
        let pe = self.u32(0x3c)?;
        if self.u32(pe)? != 0x4550 || self.u16(pe + 4)? != 0x14c {
            return None;
        }
        let sections = self.u16(pe + 6)?;
        let len = self.u16(pe + 20)?;
        let opt = pe + 24;
        if !(1..=96).contains(&sections)
            || len < 216
            || self.u16(opt)? != 0x10b
            || self.u16(opt + 68)? != 2
            || self.u32(opt + 200)? != 0
            || self.u32(opt + 208)? != 0
        {
            return None;
        }
        for field in [40, 48] {
            if self.u16(opt + field)? != 5 || self.u16(opt + field + 2)? > 1 {
                return None;
            }
        }
        let headers = self.u32(opt + 60)?;
        let table = opt + len;
        self.0.get(table..table + 40 * sections)?;
        let offset = |rva: usize| {
            if rva < headers {
                return Some(rva);
            }
            for i in 0..sections {
                let at = table + 40 * i;
                let address = self.u32(at + 12)?;
                if rva >= address && rva - address < self.u32(at + 16)? {
                    let pos = self.u32(at + 20)?.checked_add(rva - address)?;
                    return (pos < self.0.len()).then_some(pos);
                }
            }
            None
        };
        let directory = offset(self.u32(opt + 104)?)?;
        let mut result = Vec::new();
        for i in 0..128 {
            let entry = directory + 20 * i;
            let name = self.u32(entry + 12)?;
            if name == 0 {
                return (!result.is_empty()).then_some(result);
            }
            let dll = self.name(offset(name)?)?.to_ascii_lowercase();
            let mut lookup = self.u32(entry)?;
            if lookup == 0 {
                lookup = self.u32(entry + 16)?;
            }
            let thunks = offset(lookup)?;
            for j in 0..4096 {
                let slot = self.u32(thunks + 4 * j)?;
                if slot == 0 {
                    break;
                }
                if j == 4095 {
                    return None;
                }
                let symbol = if slot & 0x80000000 != 0 {
                    format!("#{}", slot & 0xffff)
                } else {
                    self.name(offset(slot)?.checked_add(2)?)?.to_owned()
                };
                result.push((dll.clone(), symbol));
            }
        }
        None
    }
}

fn main() -> io::Result<()> {
    let exe = env::args_os()
        .nth(1)
        .ok_or_else(|| io::Error::other("Executable required"))?;
    let data = fs::read(exe)?;
    let imports = Image(&data)
        .imports()
        .ok_or_else(|| io::Error::other("Invalid Windows XP x86 GUI target or import directory"))?;
    for (dll, symbol) in imports {
        println!("{dll}\t{symbol}");
    }
    Ok(())
}

#[test]
fn malformed_executables_and_names_are_rejected() {
    let mut buffer = [0; 512];
    buffer[..2].copy_from_slice(b"MZ");
    buffer[60..64].fill(255);
    for len in 0..=buffer.len() {
        assert!(Image(&buffer[..len]).imports().is_none());
    }
    assert_eq!(Image(b"OpenFile\0").name(0), Some("OpenFile"));
    assert!(Image(b"Open\tFile\0").name(0).is_none());
    assert!(Image(&[b'a'; 512]).name(0).is_none());
}
