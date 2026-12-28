//! Time wrapping for looping animation channels. The two subsequent
//! consumers store binary32, even when the translator promotes ST0.
// Looping tracks need a floating result, including signed zero and
// integral values beyond i32. Work on bits to retain subnormal inputs.
#[no_mangle]
pub extern "C" fn animation_floor(bits: u32) -> u32 {
    let magnitude = bits & 0x7fff_ffff;
    let exponent = magnitude >> 23;
    if magnitude == 0 || exponent >= 150 {
        return if magnitude > 0x7f80_0000 {
            bits | 0x0040_0000
        } else {
            bits
        };
    }
    let negative = bits >> 31;
    if exponent < 127 {
        return if negative == 1 { 0xbf80_0000 } else { 0 };
    }
    let step = 1u32 << (150 - exponent);
    let mask = step - 1;
    if bits & mask == 0 {
        bits
    } else {
        (bits & !mask) + negative * step
    }
}

#[inline]
fn wrap(ratio: u32, period: f32, time: f32, wide: bool) -> f32 {
    let count = f32::from_bits(animation_floor(ratio));
    if wide {
        (time as f64 - count as f64 * period as f64) as f32
    } else {
        time - count * period
    }
}

// The decoder verifies the call and both stores. All offsets are relative to
// the incoming stack, before the guest pops its four-byte argument.
#[no_mangle]
pub unsafe extern "C" fn dr_loop_time(stack: *const u8, layout: u32) -> u32 {
    let period_offset = (layout & 255) as usize;
    let ratio = stack.cast::<u32>().read_unaligned();
    let period = stack.add(period_offset).cast::<f32>().read_unaligned();
    let time = stack.add(0x44).cast::<f32>().read_unaligned();
    wrap(ratio, period, time, layout & 256 != 0).to_bits()
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn channels_preserve_rounding_and_offsets() {
        let mut frame = [0x55u8; 108];
        let mut seed = 139u32;
        for i in 0..100_000 {
            seed = seed.wrapping_mul(1664525).wrapping_add(1013904223);
            let time = (seed as i32 as f32) / 8192.;
            let period = ((seed >> 17) + 1) as f32 / 333.;
            let ratio = time / period;
            let at = [0x24, 0x20, 0x64, 0x24][i % 4];
            frame[..4].copy_from_slice(&ratio.to_ne_bytes());
            frame[at..at + 4].copy_from_slice(&period.to_ne_bytes());
            frame[0x44..0x48].copy_from_slice(&time.to_ne_bytes());
            let saved = frame;
            let cycles = ratio.floor();
            let expected = [
                time - (cycles * period),
                (time as f64 - f64::from(cycles) * f64::from(period)) as f32,
            ];
            for (mode, v) in expected.into_iter().enumerate() {
                let actual = unsafe { dr_loop_time(frame.as_ptr(), (at | (mode << 8)) as u32) };
                assert_eq!(actual, v.to_bits());
            }
            assert_eq!(saved, frame);
        }
    }

    #[test]
    fn use_the_pushed_quotient_including_boundary_cases() {
        for (q, p, t, answer) in [
            (-0.25f32, 4., -1., 3.),
            (2., 2., 4., 0.),
            (1., 2., 4., 2.),
            (0., 2., -0., -0.),
        ] {
            for mode in [false, true] {
                assert_eq!(
                    wrap(q.to_bits(), p, t, mode).to_bits(),
                    (answer as f32).to_bits()
                );
            }
        }
    }
}
