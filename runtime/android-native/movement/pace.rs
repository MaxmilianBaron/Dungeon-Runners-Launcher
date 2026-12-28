// Camera, actor contacts and terrain use the same clock. A period is the
// time between two game samples, delivery includes the GPU worker's jitter.
#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct Step {
    pub span: f32,
    pub distance: f32,
    pub tail: f32,
}

#[no_mangle]
pub extern "C" fn mobile_step(
    estimate: f32,
    sampled: f32,
    delivered: f32,
    prior_distance: f32,
    left: f32,
) -> Step {
    if !estimate.is_finite() || estimate <= 0.0 {
        return Step::default();
    }
    let base = estimate.clamp(12.0, 440.0);
    let initial = Step {
        span: base,
        ..Step::default()
    };
    if !(12.0..480.0).contains(&sampled) || !(12.0..480.0).contains(&delivered) {
        return initial;
    }
    if !(0.0..=1.0).contains(&left) || !(0.0..=480.0).contains(&prior_distance) {
        return initial;
    }
    let carry = (prior_distance * left).min(104.0);
    let distance = (sampled + carry).min(480.0);
    if prior_distance == 0.0 {
        return Step {
            distance,
            ..initial
        };
    }

    // A late worker completion has already spent part of this stride.
    // Compensate only for that delivery skew, not the entire frame time.
    // Cap the adjustment at 2.1 ms so a stall cannot cause a jump.
    let bound = (base * 0.28).min(48.0);
    let skew = (delivered - sampled).clamp(-35.0, 35.0);
    let correction = (distance - base) * 0.77 - (base * 0.025).min(2.75) - 0.06 * skew;
    let span = (base + correction.max(-bound).min(bound)).clamp(12.0, 440.0);
    // Start the smooth stop earlier on slow devices. Its integral stays
    // unchanged and a late delivery never projects beyond the last sample.
    let tail = (span * 0.39).min(52.0).min(440.0 - span);
    Step {
        span,
        distance,
        tail,
    }
}

#[no_mangle]
pub extern "C" fn mobile_remaining(span: f32, tail: f32, ms: f32) -> f32 {
    if !(span > 0.0 && ms >= 0.0 && ms < span + tail) {
        return 0.0;
    }
    if tail <= 0.0 || ms <= span - tail {
        return (1.0 - ms / span).clamp(0.0, 1.0);
    }
    let end = span + tail - ms;
    end * end / (4.0 * span * tail)
}

// One state per active motion stream. Only advance on an accepted game sample.
#[no_mangle]
pub extern "C" fn mobile_cadence(mean: &mut f32, variation: &mut f32, delta: f32) -> f32 {
    let dt = delta.clamp(12., 440.);
    if *mean == 0. {
        *mean = dt;
        return dt;
    }
    let error = dt - *mean;
    *variation += 0.22 * (error.abs() - *variation);
    *mean += 0.28 * error;
    (*mean + (*variation * 0.55).min(32.)).clamp(12., 440.)
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn new_epoch_and_stall_discard_debt() {
        for t in [0.0, -1.0, f32::NAN, 480.0, 2048.0] {
            for s in [
                mobile_step(170., 160., t, 155., 0.8),
                mobile_step(170., t, 160., 155., 0.8),
            ] {
                assert_eq!((s.distance, s.span, s.tail), (0., 170., 0.));
            }
        }
        let start = mobile_step(120., 130., 170., 0., 1.);
        assert_eq!((start.distance, start.span, start.tail), (130., 120., 0.));
    }

    #[test]
    fn late_delivery_shortens_only_the_clock() {
        let step = |delivered| mobile_step(120., 120., delivered, 120., 0.04);
        let (normal, late) = (step(120.), step(155.));
        assert_eq!(late.distance, normal.distance);
        assert!(late.span < normal.span && normal.span - late.span <= 2.101);
        assert_eq!(late.span, step(395.).span);
        assert!(step(100.).span > normal.span);
    }

    #[test]
    fn remains_inside_observed_motion() {
        for i in 0..2048 {
            let step = mobile_step(
                (i % 450 + 1) as f32,
                ((i * 11) % 460 + 12) as f32,
                ((i * 29) % 460 + 12) as f32,
                181.,
                (i % 32) as f32 / 32.,
            );
            assert!(step.span + step.tail <= 440.0);
            let mut last = mobile_remaining(step.span, step.tail, 0.);
            assert_eq!(last, 1.);
            for tick in 1..=450 {
                let v = mobile_remaining(step.span, step.tail, tick as f32);
                assert!(v >= 0. && v <= last);
                last = v;
            }
            assert_eq!(last, 0.);
        }
    }
}
