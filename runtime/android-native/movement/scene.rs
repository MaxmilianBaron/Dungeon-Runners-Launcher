use crate::track::{mobile_track, Velocity};

// Visible anchors only. A nonzero handle is local to this view, never a server id.
#[repr(C)]
#[derive(Default, Copy, Clone)]
pub struct Pose {
    x: f32,
    y: f32,
    z: f32,
    flags: u32,
    prior: u32,
    handle: u32,
    vx: f32,
    vy: f32,
    history: u32,
}
const FLOOR: u32 = 1;

const MERGED: u32 = 4;
const LIMIT: usize = 512;

fn advance(old: &[Pose], current: &mut [Pose], ms: u32, serial: &mut u32) {
    let mut used = [false; LIMIT];
    for p in current {
        p.handle = 0;
        p.history = 0;
        p.vx = 0.;
        p.vy = 0.;
        if !p.x.is_finite() || !p.y.is_finite() || !p.z.is_finite() || p.flags & MERGED != 0 {
            continue;
        }
        let i = p.prior as usize;
        if let (Some(q), Some(taken)) = (old.get(i), used.get_mut(i)) {
            if !*taken && q.handle != 0 && q.flags == p.flags && p.flags & FLOOR != 0 {
                let v = mobile_track(
                    p.x - q.x,
                    p.y - q.y,
                    p.z - q.z,
                    ms as f32,
                    Velocity {
                        x: q.vx,
                        y: q.vy,
                        history: q.history,
                    },
                );
                if v.history != 0 {
                    *taken = true;
                    p.handle = q.handle;
                    p.vx = v.x;
                    p.vy = v.y;
                    p.history = v.history;
                    continue;
                }
            }
        }
        *serial = serial.wrapping_add(1).max(1);
        p.handle = *serial;
    }
}

// The renderer owns two disjoint buffers, valid only during this call.
#[no_mangle]
pub unsafe extern "C" fn mobile_scene(
    old: *const Pose,
    n: u32,
    now: *mut Pose,
    m: u32,
    ms: u32,
    serial: *mut u32,
) -> u32 {
    if n as usize > LIMIT
        || m as usize > LIMIT
        || serial.is_null()
        || (n > 0 && old.is_null())
        || (m > 0 && now.is_null())
    {
        return 0;
    }
    let old = if n == 0 {
        &[]
    } else {
        core::slice::from_raw_parts(old, n as usize)
    };
    let now = if m == 0 {
        &mut []
    } else {
        core::slice::from_raw_parts_mut(now, m as usize)
    };
    advance(old, now, ms, &mut *serial);
    1
}

#[cfg(test)]
mod tests {
    use super::*;
    fn pose(x: f32, prior: u32) -> Pose {
        Pose {
            x,
            prior,
            flags: 3,
            ..Default::default()
        }
    }
    #[test]
    fn reorder_and_remove() {
        assert_eq!(core::mem::size_of::<Pose>(), 36);
        let mut serial = 0;
        let mut a = [pose(8., 0), pose(0., 0)];
        advance(&[], &mut a, 150, &mut serial);
        let mut b = [pose(3., 1), pose(7., 0), pose(4., 1)];
        advance(&a, &mut b, 150, &mut serial);
        assert_eq!(b[0].handle, a[1].handle);
        assert_eq!(b[1].handle, a[0].handle);
        assert_ne!(b[2].handle, b[0].handle);
        assert_eq!(b[0].vx, 0.02);
        let mut c = [pose(4., 0)];
        advance(&[], &mut c, 150, &mut serial);
        assert_ne!(c[0].handle, b[0].handle);
        assert_eq!(c[0].history, 0);
    }
    #[test]
    fn reject_invalid_merged_and_discontinuous() {
        let mut serial = 0;
        let mut a = [pose(0., 0)];
        advance(&[], &mut a, 150, &mut serial);
        let mut b = [
            pose(f32::NAN, 0),
            pose(0., 0),
            pose(999., 0),
            pose(0., 0),
            pose(0., u32::MAX),
        ];
        b[1].flags |= 4;
        b[3].flags = 1;
        advance(&a, &mut b, 150, &mut serial);
        assert_eq!(b[0].handle, 0);
        assert_eq!(b[1].handle, 0);
        assert!(b.iter().all(|p| p.history == 0 && p.handle != a[0].handle));
        advance(&a, &mut b, 500, &mut serial);
        assert!(b.iter().all(|p| p.history == 0));
    }
    #[test]
    fn bounded_ffi() {
        unsafe {
            let mut s = 0;
            assert_eq!(
                mobile_scene(core::ptr::null(), 0, core::ptr::null_mut(), 0, 0, &mut s),
                1
            );
            assert_eq!(
                mobile_scene(core::ptr::null(), 1, core::ptr::null_mut(), 0, 0, &mut s),
                0
            );
            let mut b = [pose(0., 0); 513];
            assert_eq!(
                mobile_scene(core::ptr::null(), 0, b.as_mut_ptr(), 513, 0, &mut s),
                0
            );
            assert_eq!(
                mobile_scene(core::ptr::null(), 0, b.as_mut_ptr(), 512, 0, &mut s),
                1
            );
            assert_eq!(s, 512);
        }
    }
}
