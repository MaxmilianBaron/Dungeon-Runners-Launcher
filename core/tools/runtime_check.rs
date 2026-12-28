//! Host-side format checks. The APK builder passes one binary over stdin.
use dungeon_client_core::elf;
use std::io::{self, Read};

fn main() -> io::Result<()> {
    let mode = std::env::args().nth(1).unwrap_or_default();
    let mut buffer = Vec::new();
    const MAX_LIBRARY: u64 = 256 << 20;
    io::stdin()
        .lock()
        .take(MAX_LIBRARY + 1)
        .read_to_end(&mut buffer)?;
    let valid = buffer.len() as u64 <= MAX_LIBRARY
        && match mode.as_str() {
            "arm-clock" => elf::arm_clock(&buffer),
            "large-pages" => elf::large_pages(&buffer),
            _ => return Err(io::Error::other("Unknown runtime check")),
        };
    if !valid {
        std::process::exit(2);
    }
    Ok(())
}
