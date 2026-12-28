//! ARMv7 jump tables. Unmodified pages share the process's unlinked
//! template. A failed setup/allocation retains the normal heap allocator.
use core::sync::atomic::{AtomicU32, Ordering};

// One bit per 4 KiB in the guest's 32-bit address space. A slot is tracked by
// address, not guest index, so competing installations can free their loser.
const WORDS: usize = 1 << (32 - 12 - 5);
struct Mappings([AtomicU32; WORDS]);

impl Mappings {
    const fn new() -> Self {
        Self([const { AtomicU32::new(0) }; WORDS])
    }
    fn bit(&self, base: u32) -> (&AtomicU32, u32) {
        let page = base >> 12;
        (&self.0[(page >> 5) as usize], 1 << (page & 31))
    }
    fn mark(&self, base: u32) {
        let (word, mask) = self.bit(base);
        word.fetch_or(mask, Ordering::Release);
    }
    fn take(&self, base: u32) -> bool {
        if base & 4095 != 0 {
            return false;
        }
        let (word, mask) = self.bit(base);
        word.fetch_and(!mask, Ordering::AcqRel) & mask != 0
    }
}

#[cfg(all(target_os = "linux", target_pointer_width = "32"))]
mod arm {
    use super::Mappings;
    use core::{
        ffi::c_void,
        ptr,
        sync::atomic::{AtomicI32, Ordering},
    };
    const TABLE: usize = 65536 * 4;
    const O_CLOEXEC: i32 = 0x80000;
    const PRIVATE: i32 = 2;
    const READ_WRITE: i32 = 3;
    static TEMPLATE: AtomicI32 = AtomicI32::new(-1);
    static MAPPED: Mappings = Mappings::new();

    extern "C" {
        fn mkostemp(path: *mut u8, flags: i32) -> i32;
        fn unlink(path: *const u8) -> i32;
        fn close(fd: i32) -> i32;
        fn write(fd: i32, buf: *const u8, count: usize) -> isize;
        fn mmap(
            base: *mut c_void,
            size: usize,
            prot: i32,
            flags: i32,
            fd: i32,
            offset: i32,
        ) -> *mut c_void;
        fn munmap(addr: *mut c_void, size: usize) -> i32;
    }

    // Called after the translator has initialized all default dispatch entries.
    #[no_mangle]
    pub unsafe extern "C" fn dr_table_start(default: *const u8, length: usize) {
        if length != TABLE || default.is_null() || TEMPLATE.load(Ordering::Acquire) != -1 {
            return;
        }
        let mut name = *b"/tmp/drtables-XXXXXX\0";
        let fd = mkostemp(name.as_mut_ptr(), O_CLOEXEC);
        if fd < 0 {
            return;
        }
        if unlink(name.as_ptr()) != 0
            || write(fd, default, TABLE) != TABLE as isize
            || TEMPLATE
                .compare_exchange(-1, fd, Ordering::Release, Ordering::Relaxed)
                .is_err()
        {
            close(fd);
        }
    }

    #[no_mangle]
    pub unsafe extern "C" fn dr_table_alloc() -> *mut c_void {
        let fd = TEMPLATE.load(Ordering::Acquire);
        if fd < 0 {
            return ptr::null_mut();
        }
        let p = mmap(ptr::null_mut(), TABLE, READ_WRITE, PRIVATE, fd, 0);
        if p as usize == usize::MAX {
            return ptr::null_mut();
        }
        if p.is_null() || p as usize & 4095 != 0 {
            munmap(p, TABLE);
            return ptr::null_mut();
        }
        MAPPED.mark(p as u32);
        p
    }

    #[no_mangle]
    pub unsafe extern "C" fn dr_table_release(p: *mut c_void) -> i32 {
        if !MAPPED.take(p as u32) {
            return 0;
        }
        munmap(p, TABLE);
        1
    }

    // Runs only at translator teardown, after the last table release.
    #[no_mangle]
    pub unsafe extern "C" fn dr_table_end() {
        let fd = TEMPLATE.swap(-1, Ordering::AcqRel);
        if fd >= 0 {
            close(fd);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn address_ownership_is_unique_even_for_competing_allocations() {
        let m = Mappings::new();
        for a in [0x1000, 0x1f000, 0x20000, 0x8000_0000, 0xffff_f000] {
            m.mark(a);
            assert!(!m.take(a + 16));
        }
        for a in [0x20000, 0x1f000, 0xffff_f000, 0x1000, 0x8000_0000] {
            assert!(m.take(a));
            assert!(!m.take(a));
        }
        assert!(!m.take(0x4000));
    }
}
