// All ages are measured in original game frames, never display refreshes.
// The renderer has already reserved the visible set and the most recent
// images. Only idle, immutable world images enter this list.
const MIB: u32 = 1024 * 1024;
const INVALID: u32 = u32::MAX;
const KEEP: u32 = 2;

#[repr(C)]
#[derive(Clone, Copy)]
pub struct Candidate {
    age: u32,
    bytes: u32,
    flags: u32,
    slot: u32,
}

// Prefer a surface from the last turn over a one-off distant one. Small
// animated textures can take more than one short walk to cycle back. Admit
// these for longer only if we have actually paid to load them twice.
fn select(rows: &mut [Candidate], room: u32, ordinary: u32, oldest: u32) -> u32 {
    let mut left = room.min(22 * MIB);
    let mut regular = ordinary.min(left);
    let mut periodic = (2 * MIB).min(regular);
    let mut saved = 0;
    let mut ages = 0u32;
    // Scan compact candidates, not the 4096-slot texture table per age.
    // The small reserve also counts against the ordinary idle allowance.
    for row in rows.iter_mut() {
        row.flags &= 1;
        if row.flags == 1 && row.age <= 36 && row.bytes <= 128 * 1024 && row.bytes <= periodic {
            row.flags |= KEEP;
            periodic -= row.bytes;
            regular -= row.bytes;
            left -= row.bytes;
            saved += row.bytes;
        } else if row.age > 0 && row.age <= oldest && row.bytes <= left {
            ages |= 1u32 << row.age;
        }
    }
    // Avoid dropping a whole group on a change from seven to two protected
    // frames. Additional space must fit below the current zone budget.
    // Only visit populated age buckets, still in ascending age and slot order.
    while ages != 0 && left != 0 {
        let age = ages.trailing_zeros();
        ages &= ages - 1;
        for row in rows.iter_mut() {
            if row.age != age || row.flags & KEEP != 0 || row.bytes > left {
                continue;
            }
            if row.bytes > regular && age > 7 && row.flags & 1 == 0 {
                continue;
            }
            row.flags |= KEEP;
            left -= row.bytes;
            regular = regular.saturating_sub(row.bytes);
            saved += row.bytes;
        }
    }
    // Let previously reloaded surfaces bridge a longer camera turn only
    // from unused regular space. Never displace a younger visible set.
    let mut spare = regular.min(left).min(4 * MIB);
    for row in rows.iter_mut() {
        if spare == 0 {
            break;
        }
        if row.flags == 1
            && row.age > oldest
            && row.age <= 36
            && row.bytes > 128 * 1024
            && row.bytes <= spare
        {
            row.flags |= KEEP;
            spare -= row.bytes;
            saved += row.bytes;
        }
    }
    saved
}

// The caller owns a disjoint, initialized array for the duration of this call.
// Only the KEEP bit changes. No GL object or content pointer crosses this ABI.
#[no_mangle]
pub unsafe extern "C" fn mobile_residency(
    rows: *mut Candidate,
    n: u32,
    room: u32,
    ordinary: u32,
    oldest: u32,
) -> u32 {
    if n == 0 {
        return 0;
    }
    if rows.is_null() || !rows.is_aligned() || n > 4096 || oldest > 22 {
        return INVALID;
    }
    select(
        core::slice::from_raw_parts_mut(rows, n as usize),
        room,
        ordinary,
        oldest,
    )
}

#[cfg(test)]
mod tests {
    use super::*;
    fn row(age: u32, bytes: u32, returning: bool) -> Candidate {
        Candidate {
            age,
            bytes,
            flags: returning as u32,
            slot: 1,
        }
    }
    #[test]
    fn short_turn_and_low_headroom() {
        let mut r = [row(3, 5 * MIB, false); 4];
        assert_eq!(select(&mut r, 22 * MIB, 6 * MIB, 10), 20 * MIB);
        assert_eq!(select(&mut r, 6 * MIB, 6 * MIB, 10), 5 * MIB);
        assert_eq!(select(&mut r, 0, 6 * MIB, 10), 0);
        assert!(r.iter().all(|v| v.flags & KEEP == 0));
    }
    #[test]
    fn only_observed_reuse_extends_an_animation() {
        let mut r = [
            row(37, 4096, true),
            row(25, 4096, false),
            row(25, 4096, true),
            row(25, MIB, true),
            row(4, MIB, false),
        ];
        assert_eq!(select(&mut r, 2 * MIB, MIB, 10), MIB + 4096);
        assert_eq!(r.map(|t| t.flags), [1, 0, 3, 1, 2]);
    }
    #[test]
    fn use_only_surplus_for_reloaded_world_maps() {
        let mut r = [row(25, MIB, true), row(25, MIB, false), row(4, MIB, false)];
        assert_eq!(select(&mut r, MIB, MIB, 16), MIB);
        assert_eq!(r.map(|t| t.flags), [1, 0, KEEP]);
        assert_eq!(select(&mut r, 3 * MIB, 3 * MIB, 16), 2 * MIB);
        assert_eq!(r.map(|t| t.flags), [3, 0, KEEP]);
    }
    #[test]
    fn never_exceed_the_byte_ceiling() {
        let mut r = [row(0, 0, false); 128];
        for i in 0..1024u32 {
            for (j, t) in r.iter_mut().enumerate() {
                let v = i.wrapping_mul(1733) ^ (j as u32).wrapping_mul(131071);
                *t = row(3 + v % 45, 1 + v % (4 * MIB), v.is_multiple_of(3));
            }
            let room = i * 65536;
            let saved = select(&mut r, room, 6 * MIB, 10);
            assert!(saved <= room.min(22 * MIB));
            assert_eq!(
                saved,
                r.iter()
                    .filter(|v| v.flags & KEEP != 0)
                    .map(|v| v.bytes)
                    .sum::<u32>()
            );
        }
    }
}
