fn valid_range(count: u32, vertices: u32) -> bool {
    (3..=65535).contains(&vertices) && count != 0 && count <= 131072 * 3 && count.is_multiple_of(3)
}

// The producer reserves exactly count u16 slots. A sequential range is
// uninitialized until this function writes it. Never read that path.
#[no_mangle]
pub unsafe extern "C" fn mobile_indices(
    dst: *mut u16,
    count: u32,
    vertices: u32,
    first: u32,
    kind: u32,
) -> u32 {
    if dst.is_null() || !dst.is_aligned() || !valid_range(count, vertices) {
        return 0;
    }
    match kind {
        1 if count == vertices => {
            for i in 0..count {
                dst.add(i as usize).write(i as u16);
            }
        }
        2 if first <= 65535 => {
            for v in core::slice::from_raw_parts_mut(dst, count as usize) {
                let relative = (*v as u32).wrapping_sub(first);
                if relative >= vertices {
                    return 0;
                }
                *v = relative as u16;
            }
        }
        _ => return 0,
    }
    1
}

// A caller-owned, aligned range of count little-endian u32 indices.
// Read each wide value before writing its narrow result. Raw pointers
// avoid overlapping shared and mutable slices. No per-draw allocation.
#[no_mangle]
pub unsafe extern "C" fn mobile_narrow_indices(
    raw: *mut u32,
    count: u32,
    vertices: u32,
    first: u32,
) -> u32 {
    if raw.is_null() || !raw.is_aligned() || !valid_range(count, vertices) {
        return 0;
    }
    let out = raw.cast::<u16>();
    for i in 0..count as usize {
        let value = raw.add(i).read();
        if value < first || value - first >= vertices {
            return 0;
        }
        out.add(i).write((value - first) as u16);
    }
    1
}
