// The original broad-phase sphere intersection runs before these six planes.
// Preserve the x87 single-precision reduction order, including tangencies.
#[no_mangle]
pub unsafe extern "C" fn sphere_planes(
    _: *mut u8,
    planes: *const [f32; 4],
    sphere: *const [f32; 4],
) -> u32 {
    if (planes as usize | sphere as usize) & 3 == 0 {
        sphere_test::<true>(planes, sphere)
    } else {
        sphere_test::<false>(planes, sphere)
    }
}

#[inline(always)]
unsafe fn floats<const ALIGNED: bool, const N: usize>(data: *const [f32; N]) -> [f32; N] {
    if ALIGNED {
        data.read()
    } else {
        data.read_unaligned()
    }
}

unsafe fn sphere_test<const ALIGNED: bool>(
    planes: *const [f32; 4],
    sphere: *const [f32; 4],
) -> u32 {
    let [x, y, z, r] = floats::<ALIGNED, 4>(sphere);
    for i in 0..6 {
        let [a, b, c, d] = floats::<ALIGNED, 4>(planes.add(i));
        let distance = d - (z * c + y * b + x * a);
        if distance > 0.0 && distance > r {
            return 0;
        }
    }
    1
}

#[no_mangle]
pub unsafe extern "C" fn box_planes(
    _: *mut u8,
    planes: *const [f32; 4],
    bounds: *const [f32; 6],
    flags: *mut u32,
) -> u32 {
    let mask = flags.read_unaligned();
    if mask & 63 == 63 {
        return 1;
    }
    if (planes as usize | bounds as usize) & 3 == 0 {
        if mask & 63 == 0 {
            box_test::<true, false>(planes, bounds, flags, mask)
        } else {
            box_test::<true, true>(planes, bounds, flags, mask)
        }
    } else {
        box_test::<false, true>(planes, bounds, flags, mask)
    }
}

unsafe fn box_test<const ALIGNED: bool, const SPARSE: bool>(
    planes: *const [f32; 4],
    bounds: *const [f32; 6],
    flags: *mut u32,
    mut mask: u32,
) -> u32 {
    let [x, y, z, u, v, w] = floats::<ALIGNED, 6>(bounds);
    // Visit only planes not resolved by the parent, in original order.
    let mut remaining = if SPARSE { !mask & 63 } else { 6 };
    while remaining != 0 {
        let i = if SPARSE {
            remaining.trailing_zeros() as usize
        } else {
            6 - remaining as usize
        };
        remaining = if SPARSE {
            remaining & (remaining - 1)
        } else {
            remaining - 1
        };
        let bit = 1u32 << i;
        let [a, b, c, d] = floats::<ALIGNED, 4>(planes.add(i));
        // Reuse six products across eight corners. Comparing after subtraction
        // matters for large coordinates and corners close to the clip plane.
        let (x, y, z, u, v, w) = (x * a, y * b, z * c, u * a, v * b, w * c);
        let behind = |s: f32| s - d < -0.0001f32;
        let first = behind(x + y + z);
        if first != behind(v + w + u) {
            continue;
        }
        // Independent corner pairs keep both arithmetic chains available
        // without changing the order of addition within any single corner.
        if (first != behind(y + w + x))
            | (first != behind(v + w + x))
            | (first != behind(v + z + x))
            | (first != behind(z + u + y))
            | (first != behind(w + u + y))
            | (first != behind(z + u + v))
        {
            continue;
        }
        if first {
            flags.write_unaligned(128);
            return 0;
        }
        mask |= bit;
    }
    flags.write_unaligned(mask);
    1
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn clip_each_plane_and_reuse_parent_mask() {
        let bounds = [-1., -1., -1., 1., 1., 1.];
        let sphere = [0., 0., 0., 1.];
        for i in 0..6 {
            let mut planes = [[0.; 4]; 6];
            planes[i][i % 3] = if i < 3 { 1. } else { -1. };
            for (d, visible, expected) in [(-2., 1, 63), (1., 1, 63 ^ (1 << i)), (2., 0, 128)] {
                planes[i][3] = d;
                let mut mask = 0;
                unsafe {
                    assert_eq!(
                        sphere_planes(core::ptr::null_mut(), planes.as_ptr(), &sphere),
                        visible
                    );
                    assert_eq!(
                        box_planes(core::ptr::null_mut(), planes.as_ptr(), &bounds, &mut mask),
                        visible
                    );
                    assert_eq!(mask, expected);
                    mask = 1 << i;
                    assert_eq!(
                        box_planes(core::ptr::null_mut(), planes.as_ptr(), &bounds, &mut mask),
                        1
                    );
                    assert_eq!(mask, 63);
                }
            }
        }
    }
}
