//! Values are bit flags, independent of the order reported by the OS.
pub const ARM: u32 = 1;
pub const ARM64: u32 = 2;
pub const X86: u32 = 4;
pub const X64: u32 = 8;
pub const MIN_API: u32 = 26;
pub const SMALL_PAGE: u32 = 4096;

/// Only select a profile present both on the device and in this installation.
pub fn installed(api: u32, offered: u32, packaged: u32, page_size: u32) -> u32 {
    if api < MIN_API {
        return 0;
    }
    let available = offered & packaged;
    let prefer64 = page_size > SMALL_PAGE;
    for abi in [
        X64,
        X86,
        if prefer64 { ARM64 } else { ARM },
        if prefer64 { ARM } else { ARM64 },
    ] {
        if available & abi != 0 {
            return abi;
        }
    }
    0
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn only_installed_abis_are_selected() {
        for api in [25, 26, 34, 36] {
            for page in [4096, 16384] {
                for offered in 0..16 {
                    for packed in 0..16 {
                        let found = installed(api, offered, packed, page);
                        let usable = offered & packed;
                        let expected = if api < 26 {
                            0
                        } else if usable & X64 != 0 {
                            X64
                        } else if usable & X86 != 0 {
                            X86
                        } else if page > 4096 && usable & ARM64 != 0 {
                            ARM64
                        } else if usable & ARM != 0 {
                            ARM
                        } else {
                            usable & ARM64
                        };
                        assert_eq!(found, expected);
                    }
                }
            }
        }
    }
}
