//! Borrow the renderer-owned buffers for one call. No ownership crosses the ABI.
use super::package::{self, Chunk, Range, Record, GROUPS, MAX_BYTES};

unsafe fn bytes<'a>(p: *const u8, len: u32) -> Option<&'a [u8]> {
    if p.is_null() || len as usize > MAX_BYTES {
        return None;
    }
    Some(unsafe { core::slice::from_raw_parts(p, len as usize) })
}

#[no_mangle]
pub unsafe extern "C" fn dr_pki_directory(
    p: *const u8,
    len: u32,
    out: &mut [Range; GROUPS],
) -> u32 {
    unsafe { bytes(p, len) }
        .and_then(|b| package::directory(b, out))
        .unwrap_or(0)
}

#[no_mangle]
pub unsafe extern "C" fn dr_pki_fill(
    p: *const u8,
    len: u32,
    strings: u32,
    range: Range,
    out: *mut Record,
) -> u32 {
    if range.count == 0 || range.count > 100_000 || out.is_null() {
        return 0;
    }
    let records = unsafe { core::slice::from_raw_parts_mut(out, range.count as usize) };
    unsafe { bytes(p, len) }
        .and_then(|b| package::fill(b, strings, range, records))
        .unwrap_or(0) as u32
}

#[no_mangle]
pub unsafe extern "C" fn dr_pki_find(
    p: *const u8,
    len: u32,
    strings: u32,
    list: *const Record,
    count: u32,
    key: u32,
    wanted: *const u8,
    n: u32,
) -> u32 {
    if list.is_null() || count == 0 || count > 100_000 || n > 255 || (n != 0 && wanted.is_null()) {
        return 0;
    }
    let records = unsafe { core::slice::from_raw_parts(list, count as usize) };
    let text = if n == 0 {
        &[]
    } else {
        unsafe { core::slice::from_raw_parts(wanted, n as usize) }
    };
    unsafe { bytes(p, len) }
        .and_then(|b| package::find(b, strings, records, key, text))
        .unwrap_or(0)
}

#[no_mangle]
pub unsafe extern "C" fn dr_pki_location(p: *const u8, len: u32, strings: u32, row: u32) -> u32 {
    unsafe { bytes(p, len) }
        .and_then(|b| package::location(b, strings, row))
        .unwrap_or(0)
}

#[no_mangle]
pub unsafe extern "C" fn dr_pki_chunk(
    p: *const u8,
    len: u32,
    strings: u32,
    row: u32,
    extent: u32,
    limit: u32,
    out: &mut Chunk,
) -> bool {
    let Some(c) =
        unsafe { bytes(p, len) }.and_then(|b| package::chunk(b, strings, row, extent, limit))
    else {
        return false;
    };
    *out = c;
    true
}
