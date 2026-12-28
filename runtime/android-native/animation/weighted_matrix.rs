#![no_std]
#[cfg(any(test, all(target_os = "linux", target_pointer_width = "32")))]
mod callbacks;
#[cfg(any(test, all(target_os = "linux", target_pointer_width = "32")))]
mod dispatch;
mod loop_time;
mod visibility;

// Input and output are the original packed 4x4 matrices. Read the weight
// once. Preserve the multiply, add, store order, including overlapping rows.
/// # Safety
/// Both pointers must span 16 initialized floats. The destination must be writable.
/// Unaligned and overlapping matrices are supported.
#[no_mangle]
pub unsafe extern "C" fn weighted_matrix(
    _context: *mut u8,
    dst: *mut f32,
    src: *const f32,
    weight_bits: u32,
) {
    let w = f32::from_bits(weight_bits);
    for i in 0..16 {
        let value = src.add(i).read_unaligned() * w;
        dst.add(i)
            .write_unaligned(value + dst.add(i).read_unaligned());
    }
}

// One call per locked stream. The original loop already initialized the
// zero matrix and writes three strided streams (position, normal and UV).
#[cfg(target_pointer_width = "32")]
/// # Safety
/// Provide a valid 32-bit mesh, vertex range, bone and influence tables, an aligned
/// 18-word frame, a 16-float scratch matrix and locked output streams for all vertices.
#[no_mangle]
pub unsafe extern "C" fn skin_stream(
    _context: *mut u8,
    mesh: *const u32,
    stack: *mut u32,
    scratch: *mut f32,
) {
    let first = mesh.add(11).read_unaligned() as *const u32;
    let end = mesh.add(12).read_unaligned() as *const u32;
    transform::<false>(mesh, stack, scratch, first, end);
}

#[cfg(target_pointer_width = "32")]
/// # Safety
/// The group must lie within the mesh. Provide its valid bone and influence tables,
/// an aligned 20-word frame, a 16-float scratch matrix and group-offset output streams.
#[no_mangle]
pub unsafe extern "C" fn skin_group(
    _context: *mut u8,
    mesh: *const u32,
    stack: *mut u32,
    scratch: *mut f32,
) {
    // The buffer lock already applied the group offset to the output streams.
    let group = stack.add(7).read() as *const u32;
    let base = mesh.add(11).read_unaligned() as *const u32;
    let first = base.add(group.add(1).read_unaligned() as usize * 13);
    let end = first.add(group.add(2).read_unaligned() as usize * 13);
    transform::<true>(mesh, stack, scratch, first, end);
}

#[cfg(target_pointer_width = "32")]
#[inline(always)]
unsafe fn transform<const GROUP: bool>(
    mesh: *const u32,
    stack: *mut u32,
    scratch: *mut f32,
    vertex: *const u32,
    end: *const u32,
) {
    let bones = mesh.add(6).read_unaligned() as *const u8;
    // Both strides (228 and 52 bytes) preserve word alignment. Check once
    // per lock so ARM can load floats directly into the VFP registers.
    let output = stack.add(if GROUP { 12 } else { 6 }).read() | stack.add(8).read();
    if (bones as usize | vertex as usize | output as usize) & 3 == 0 {
        transform_rows::<GROUP, true>(bones, stack, scratch, vertex, end);
    } else {
        transform_rows::<GROUP, false>(bones, stack, scratch, vertex, end);
    }
}

#[cfg(target_pointer_width = "32")]
unsafe fn transform_rows<const GROUP: bool, const ALIGNED: bool>(
    bones: *const u8,
    stack: *mut u32,
    scratch: *mut f32,
    mut vertex: *const u32,
    end: *const u32,
) {
    let position_slot = if GROUP { 12 } else { 6 };
    let temporary = if GROUP { 14 } else { 12 };
    let mut pos = stack.add(position_slot).read() as *mut f32;
    let mut normal = stack.add(8).read() as *mut f32;
    let mut uv = stack.add(10).read() as *mut u32;
    let stride = stack.add(if GROUP { 4 } else { 3 }).read() as usize / 4;
    while vertex != end {
        let next = vertex.add(13);
        // Only the final vertex leaves an observable 4x4 scratch matrix.
        // All earlier positions and normals consume just the XYZ columns.
        let mut m = if next == end {
            blend_columns::<4, ALIGNED>(bones, vertex)
        } else {
            blend_columns::<3, ALIGNED>(bones, vertex)
        };
        let v = vertex.cast::<f32>();
        let xyz = v.cast::<[f32; 6]>();
        let [x, y, z, nx, ny, nz] = if ALIGNED {
            xyz.read()
        } else {
            xyz.read_unaligned()
        };
        let mut p = [0.0; 3];
        let mut n = [0.0; 3];
        for i in 0..3 {
            p[i] = x * m[i] + y * m[i + 4] + z * m[i + 8] + m[i + 12];
            // Grouped meshes use a different x87 reduction for each axis.
            n[i] = if !GROUP {
                nx * m[i] + nz * m[i + 8] + ny * m[i + 4]
            } else if i == 0 {
                ny * m[i + 4] + nz * m[i + 8] + nx * m[i]
            } else {
                ny * m[i + 4] + nx * m[i] + nz * m[i + 8]
            };
            m[i + 12] = 0.0;
        }
        if ALIGNED {
            pos.cast::<[f32; 3]>().write(p);
            normal.cast::<[f32; 3]>().write(n);
        } else {
            pos.cast::<[f32; 3]>().write_unaligned(p);
            normal.cast::<[f32; 3]>().write_unaligned(n);
        }
        uv.cast::<[u32; 2]>()
            .write_unaligned(vertex.add(6).cast::<[u32; 2]>().read_unaligned());
        vertex = next;
        pos = pos.wrapping_add(stride);
        normal = normal.wrapping_add(stride);
        uv = uv.wrapping_add(stride);
        if vertex == end {
            scratch.cast::<[f32; 16]>().write_unaligned(m);
            stack.add(temporary).cast::<[f32; 3]>().write_unaligned(p);
            stack
                .add(temporary + 3)
                .cast::<[f32; 3]>()
                .write_unaligned(n);
        }
    }
    stack.add(position_slot).write(pos as u32);
    stack.add(8).write(normal as u32);
    stack.add(10).write(uv as u32);
}

#[cfg(target_pointer_width = "32")]
#[inline(always)]
unsafe fn blend_columns<const C: usize, const ALIGNED: bool>(
    bones: *const u8,
    vertex: *const u32,
) -> [f32; 16] {
    let mut m = [0.0f32; 16];
    let mut influence = vertex.add(9).read_unaligned() as *const u32;
    let limit = vertex.add(10).read_unaligned() as *const u32;
    if influence.wrapping_add(2) == limit && influence.add(1).read_unaligned() == 1.0f32.to_bits() {
        let index = influence.read_unaligned() as usize;
        let source = bones.add(index * 228 + 128).cast::<f32>();
        for row in 0..4 {
            for col in 0..C {
                let i = row * 4 + col;
                let element = source.add(i);
                let value = if ALIGNED {
                    element.read()
                } else {
                    element.read_unaligned()
                };
                // Preserve the accumulator's positive zero for a -0.0 input.
                m[i] = 0.0 + value;
            }
        }
        return m;
    }
    while influence != limit {
        let index = influence.read_unaligned() as usize;
        let source = bones.add(index * 228 + 128).cast::<f32>();
        let weight = f32::from_bits(influence.add(1).read_unaligned());
        for row in 0..4 {
            for col in 0..C {
                let i = row * 4 + col;
                let element = source.add(i);
                let value = if ALIGNED {
                    element.read()
                } else {
                    element.read_unaligned()
                };
                m[i] = accumulate(m[i], value, weight);
            }
        }
        influence = influence.add(2);
    }
    m
}

// ARMv7 VMLA rounds the product before the add, like the source loop.
// Do not substitute VFMA or mul_add, which round only once.
#[cfg(target_pointer_width = "32")]
#[inline(always)]
fn accumulate(mut sum: f32, value: f32, weight: f32) -> f32 {
    #[cfg(all(target_arch = "arm", skin_vmla))]
    unsafe {
        core::arch::asm!(
            "vmla.f32 {sum}, {value}, {weight}",
            sum = inout(sreg) sum,
            value = in(sreg) value,
            weight = in(sreg) weight,
            options(pure, nomem, nostack, preserves_flags)
        );
    }
    #[cfg(not(all(target_arch = "arm", skin_vmla)))]
    {
        sum += value * weight;
    }
    sum
}

// Blend one translation key. Keep the original in-place lane order even
// for packed, partially overlapping source and destination vectors.
/// # Safety
/// Both pointers must span three initialized floats. The destination must be writable.
#[no_mangle]
pub unsafe extern "C" fn animation_lerp(
    _context: *mut u8,
    dst: *mut f32,
    src: *const f32,
    weight_bits: u32,
) {
    let t = f32::from_bits(weight_bits);
    let inverse = 1.0 - t;
    for lane in 0..3 {
        let next = src.add(lane).read_unaligned() * t;
        let old = dst.add(lane).read_unaligned() * inverse;
        dst.add(lane).write_unaligned(next + old);
    }
}

// The ARM bridge saves the next key and output pointers in register order.
// Read both keys before writing the result (in-place blending is common).
/// # Safety
/// The two aligned pointer slots must reference a readable end quaternion and
/// a writable output quaternion. The start and end keys each contain four floats.
#[no_mangle]
pub unsafe extern "C" fn rotation_lerp(
    _context: *mut u8,
    pointers: *const *mut f32,
    start: *const f32,
    weight: u32,
) -> u32 {
    let end = pointers.read();
    let dst = pointers.add(1).read();
    let a = start.cast::<[f32; 4]>().read_unaligned();
    let b = end.cast::<[f32; 4]>().read_unaligned();
    let dot = ((a[2] * b[2] + a[1] * b[1]) + a[0] * b[0]) + a[3] * b[3];
    let t = f32::from_bits(weight);
    let scale = if dot < 0.0 { -t } else { t };
    let blend = |i: usize| a[i] * (1.0 - t) + b[i] * scale;
    let [x, y, z, w] = [blend(0), blend(1), blend(2), blend(3)];
    let squared = ((w * w + z * z) + y * y) + x * x;
    #[cfg(target_arch = "arm")]
    let length = {
        let result: f32;
        core::arch::asm!("vsqrt.f32 {out}, {input}", out=out(sreg) result,
            input=in(sreg) squared, options(pure, nomem, nostack));
        result
    };
    #[cfg(not(target_arch = "arm"))]
    let length = {
        extern "C" {
            fn sqrtf(value: f32) -> f32;
        }
        sqrtf(squared)
    };
    let norm = 1.0 / length;
    dst.cast::<[f32; 4]>()
        .write_unaligned([x * norm, y * norm, z * norm, w * norm]);
    a[3].to_bits()
}

// Convert one D3DX constant row, preserving forward order and unaligned data.
/// # Safety
/// The input must span count doubles and the output must hold count floats.
/// Overlapping storage must keep each subsequent input initialized.
#[no_mangle]
pub unsafe extern "C" fn effect_floats(
    _context: *mut u8,
    dst: *mut f32,
    src: *const f64,
    count: u32,
) {
    for lane in 0..count as usize {
        dst.add(lane)
            .write_unaligned(src.add(lane).read_unaligned() as f32);
    }
}

// D3DX packs each input row into four doubles. The output is dense.
// A short final row consumes only the remaining four-value registers.
/// # Safety
/// Use a 32-bit register frame with five readable words before the frame pointer.
/// The dimensions and register count must fit the supplied input and output storage.
#[no_mangle]
pub unsafe extern "C" fn effect_block(
    ctx: *mut u8,
    frame: *const u32,
    mut src: *const f64,
    mut remaining: u32,
) -> u64 {
    let width = frame.sub(5).read_unaligned();
    let height = frame.sub(3).read_unaligned();
    let arrays = frame.sub(4).read_unaligned();
    let mut dst = frame.sub(1).read_unaligned() as *mut f32;
    if width == 0 || height == 0 || remaining == 0 {
        return 0;
    }
    let stride = (width >> 2) + u32::from(width & 3 != 0);
    let mut rows = 0u32;
    let mut values = 0u32;
    for _ in 0..arrays {
        let base = src;
        for _ in 0..height {
            if remaining == 0 {
                return ((rows as u64) << 32) | values as u64;
            }
            let used = remaining.min(stride);
            let count = if used == stride { width } else { used * 4 };
            effect_floats(ctx, dst, src, count);
            rows = rows.wrapping_add(1);
            values = values.wrapping_add(count);
            remaining -= used;
            src = src.wrapping_add(4);
            dst = dst.wrapping_add(width as usize);
        }
        src = base.wrapping_add(height.wrapping_mul(stride).wrapping_mul(4) as usize);
    }
    ((rows as u64) << 32) | values as u64
}

// Expand D3DX float registers in their original forward order. Rows can
// have trailing padding and the last row can end at the register limit.
/// # Safety
/// Provide a valid 32-bit frame covering word offsets -1 through 6. The padded
/// input and the writable double buffer must span the requested register range.
#[no_mangle]
pub unsafe extern "C" fn effect_expand(
    _ctx: *mut u8,
    frame: *const u32,
    dst: *mut f64,
    width: u32,
) -> *mut f64 {
    let rows = frame.add(2).read_unaligned();
    let remaining = frame.add(4).read_unaligned();
    if rows == 0 || remaining == 0 || width == 0 {
        return dst;
    }
    let src = frame.sub(1).read_unaligned() as *const f32;
    let padding = frame.add(6).read_unaligned() as usize;
    // A row always advances by a multiple of the scalar alignment.
    // Test once per block so ARMv7 can store directly from VFP registers.
    if dst.is_aligned() && src.is_aligned() {
        expand_rows::<true>(src, dst, width, rows, remaining, padding)
    } else {
        expand_rows::<false>(src, dst, width, rows, remaining, padding)
    }
}

#[inline(always)]
unsafe fn expand_rows<const ALIGNED: bool>(
    mut src: *const f32,
    mut dst: *mut f64,
    width: u32,
    rows: u32,
    mut remaining: u32,
    padding: usize,
) -> *mut f64 {
    // Contiguous registers form one stream, including a partial last row.
    // Keep forward scalar ordering for overlapping guest ranges.
    let (width, rows) = if padding == 0 && rows > 1 {
        (width.saturating_mul(rows), 1)
    } else {
        (width, rows)
    };
    for _ in 0..rows {
        let used = remaining.min(width);
        for _ in 0..used {
            for i in 0..4 {
                if ALIGNED {
                    dst.add(i).write(src.add(i).read() as f64);
                } else {
                    dst.add(i)
                        .write_unaligned(src.add(i).read_unaligned() as f64);
                }
            }
            src = src.wrapping_add(4);
            dst = dst.wrapping_add(4);
        }
        remaining -= used;
        if remaining == 0 {
            break;
        }
        src = src.wrapping_add(padding);
    }
    dst
}

// Consume a prefix of adjacent float assignments in a verified 32-bit
// effect pass. Resume at the first unsupported entry or exit at count.
/// # Safety
/// The validated 32-bit pass, effect, parameter tables and constant banks must stay
/// live for this call. The frame must include writable words at offsets -4 through 6.
#[no_mangle]
pub unsafe extern "C" fn effect_prefix(frame: *mut u32, pass: *const u8, effect: *const u8) -> u32 {
    unsafe fn word(p: *const u8, offset: usize) -> u32 {
        p.wrapping_add(offset).cast::<u32>().read_unaligned()
    }
    unsafe fn half(p: *const u8, offset: usize) -> u32 {
        p.wrapping_add(offset).cast::<u16>().read_unaligned() as u32
    }
    let count = half(pass, 0x4a);
    let first = frame.add(3).read_unaligned();
    if first >= count {
        return 0;
    }
    let entries = word(pass, 0x30) as *const u8;
    let last_revision = word(effect, 0x34);
    let mut index = first;
    let mut registers = 0u32;
    while index < count {
        let entry = entries.wrapping_add(index as usize * 24);
        let param = word(entry, 4) as *const u8;
        let revision = word(param, 8) as *const u8;
        if word(revision, 0) > last_revision {
            let target = word(entry, 8) as *const u8;
            let bank = half(target, 4);
            if bank != 1 && bank != 2 {
                break;
            }
            let desc = word(param, 4) as *const u8;
            let table = word(pass, 0x38) as *const u8;
            if table.is_null() || word(desc, 0) != 3 {
                break;
            }
            let layout = half(table, word(target, 12) as usize);
            let width = word(desc, 0x18);
            if !matches!(layout, 0 | 1 | 3) || width == 0 || width > 4 {
                break;
            }
            let rows = word(desc, 0x10).max(1);
            let limit = half(target, 8);
            let padding = if layout == 3 { (4 - width) * 4 } else { 0 };
            let src = word(param, 0) as *const f32;
            let base = frame.sub(if bank == 2 { 3 } else { 4 }).read_unaligned();
            let dst = (base as *mut f64).wrapping_add(half(target, 6) as usize * 4);
            let end = if src.is_aligned() && dst.is_aligned() {
                expand_rows::<true>(src, dst, width, rows, limit, padding as usize)
            } else {
                expand_rows::<false>(src, dst, width, rows, limit, padding as usize)
            };
            let used = (end as usize).wrapping_sub(dst as usize) as u32 >> 5;
            frame.add(4).write_unaligned(used);
            registers = registers.wrapping_add(used);
        }
        index += 1;
    }
    if index != first {
        frame.add(3).write_unaligned(index);
    }
    registers
}

// Lower bound for packed translation and quaternion tracks. Preserve the
// guest's ordered comparison on duplicate times and unordered values.
/// # Safety
/// For positive counts, time and the first four bytes of each strided record
/// must be readable floats. The storage must cover the entire track.
#[no_mangle]
pub unsafe extern "C" fn track_lower_bound(
    mut base: *const u8,
    mut count: i32,
    time: *const f32,
    stride: u32,
) -> *const u8 {
    if count <= 0 {
        return base;
    }
    let t = time.read_unaligned();
    while count > 0 {
        let half = count >> 1;
        let mid = base.wrapping_add((half as usize).wrapping_mul(stride as usize));
        if t > mid.cast::<f32>().read_unaligned() {
            base = mid.wrapping_add(stride as usize);
            count -= half + 1;
        } else {
            count = half;
        }
    }
    base
}

// Uniform animation tracks call floor(double(time)) then convert to i32.
// Float inputs are exact in double. Match CVTTSD2SI's indefinite result.
#[no_mangle]
pub extern "C" fn uniform_key(bits: u32) -> i32 {
    let time = f32::from_bits(bits);
    if !(-2147483648.0..2147483648.0).contains(&time) {
        return i32::MIN;
    }
    let whole = time as i32;
    whole - ((whole as f32 > time) as i32)
}

// The argument and the saved time can differ. The guest uses the pushed
// value for the index, then the saved time for the interpolation weight.
/// # Safety
/// For a supported channel the stack must point to a readable and writable
/// guest frame of at least 80 bytes, with initialized time fields.
#[no_mangle]
pub unsafe extern "C" fn uniform_sample(stack: *mut u8, channel: u32) -> i32 {
    let (time, index, fraction) = match channel {
        0 => (0x34, 0x2c, 0x2c),
        1 => (0x28, 0x3c, 0x48),
        2 => (0x28, 0x38, 0x34),
        3 => (0x28, 0x2c, 0x2c),
        _ => return i32::MIN,
    };
    let key = uniform_key(stack.cast::<u32>().read_unaligned());
    let saved = stack.add(4 + time).cast::<f32>().read_unaligned();
    if index != fraction {
        stack.add(4 + index).cast::<i32>().write_unaligned(key);
    }
    stack
        .add(4 + fraction)
        .cast::<f32>()
        .write_unaligned(saved - key as f32);
    key
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn rotation_normalizes_and_uses_short_arc_in_place() {
        let start = [0.0_f32, 0.0, 0.0, 1.0];
        for sign in [1.0_f32, -1.0] {
            let mut end = [0.0_f32, 0.6 * sign, 0.0, 0.8 * sign];
            let dst = end.as_mut_ptr();
            let slots = [dst, dst];
            let old_w = unsafe {
                rotation_lerp(
                    core::ptr::null_mut(),
                    slots.as_ptr(),
                    start.as_ptr(),
                    0.5_f32.to_bits(),
                )
            };
            assert_eq!(old_w, start[3].to_bits());
            assert!((end[1] - 0.31622776).abs() < 1e-6);
            assert!((end[3] - 0.9486833).abs() < 1e-6);
            assert_eq!((end[0], end[2]), (0.0, 0.0));
        }
    }

    #[test]
    fn blend() {
        for src in 0..=17 {
            for dst in 0..=17 {
                let mut actual = core::array::from_fn::<_, 33, _>(|i| (i as f32 - 15.0) / 17.0);
                let mut expected = actual;
                for w in [0.0f32, 0.1, 0.25, 1.0, -0.5] {
                    for i in 0..16 {
                        let old = expected[dst + i];
                        expected[dst + i] = expected[src + i] * w + old;
                    }
                    unsafe {
                        let base = actual.as_mut_ptr();
                        weighted_matrix(
                            core::ptr::null_mut(),
                            base.add(dst),
                            base.add(src),
                            w.to_bits(),
                        );
                    }
                    assert_eq!(actual.map(f32::to_bits), expected.map(f32::to_bits));
                }
            }
        }
    }
}
