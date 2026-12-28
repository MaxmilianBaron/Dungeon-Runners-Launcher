// Match the original catalog by UV bit pattern and triangle order. The
// caller validates a 0x112 buffer with 32 bytes per vertex and u16 indices.
// Positions and normals vary with animation and must not enter either key.
#[inline]
fn append(key: u32, word: u32) -> u32 {
    (key ^ word).wrapping_mul(16777619)
}

#[no_mangle]
pub unsafe extern "C" fn mobile_skin_key(data: *const u8, vertices: u32, indices: u32) -> u64 {
    if data.is_null() || vertices > 65535 || indices > 131072 * 3 {
        return 0;
    }
    let mut uv = 2166136261;
    let mut order = 2166136261;
    let ids = data.add(vertices as usize * 32).cast::<u16>();
    // Interleave independent accumulators to avoid a single long dependency chain.
    let pairs = vertices.min(indices / 2) as usize;
    for i in 0..pairs {
        let p = data.add(i * 32 + 24).cast::<u32>();
        uv = append(uv, p.read_unaligned());
        order = append(order, ids.add(i * 2).read_unaligned() as u32);
        uv = append(uv, p.add(1).read_unaligned());
        order = append(order, ids.add(i * 2 + 1).read_unaligned() as u32);
    }
    for i in pairs..vertices as usize {
        let p = data.add(i * 32 + 24).cast::<u32>();
        uv = append(append(uv, p.read_unaligned()), p.add(1).read_unaligned());
    }
    for i in pairs * 2..indices as usize {
        order = append(order, ids.add(i).read_unaligned() as u32);
    }
    ((order as u64) << 32) | uv as u64
}
