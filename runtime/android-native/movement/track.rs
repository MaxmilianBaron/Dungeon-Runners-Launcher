// Input is the displacement between two observed ground contacts. Velocity
// disambiguates similar actors and never supplies a gameplay coordinate.
#[repr(C)]
#[derive(Default, Debug)]
pub struct Velocity {
    pub(crate) x: f32,
    pub(crate) y: f32,
    pub(crate) history: u32,
}

#[no_mangle]
pub extern "C" fn mobile_track(dx: f32, dy: f32, dz: f32, ms: f32, old: Velocity) -> Velocity {
    let distance = dx * dx + dy * dy;
    let rise = dz.abs() - 2.5;
    if !((12.0..=360.0).contains(&ms)
        && distance <= ms * ms * 0.14 * 0.14
        && (rise < 0. || rise * rise < 0.65 * 0.65 * distance))
    {
        return Velocity::default();
    }
    let prior = old.x * old.x + old.y * old.y;
    if distance < 1.6 * 1.6 {
        return Velocity {
            x: 0.,
            y: 0.,
            history: if old.history > 0 && prior == 0. { 2 } else { 1 },
        };
    }
    let x = dx / ms;
    let y = dy / ms;
    let speed = x * x + y * y;
    let dot = x * old.x + y * old.y;
    if old.history > 0
        && speed > 0.000025
        && prior > 0.000025
        && speed.max(prior) < 4. * speed.min(prior)
        && dot > 0.
        && dot * dot > 0.84 * 0.84 * speed * prior
    {
        Velocity {
            x: x * 0.78 + old.x * 0.22,
            y: y * 0.78 + old.y * 0.22,
            history: 1 + old.history.min(4),
        }
    } else {
        Velocity { x, y, history: 1 }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn turn_stop_and_warp() {
        let a = mobile_track(9., 0., 0., 150., Velocity::default());
        let b = mobile_track(8., 0., 0., 150., a);
        assert_eq!(b.history, 2);
        let c = mobile_track(-8., 0., 0., 150., b);
        assert_eq!(c.history, 1);
        assert!(c.x < 0.);
        let d = mobile_track(0., 0., 0., 150., c);
        assert_eq!(d.x, 0.);
        for (x, z, ms) in [
            (50., 0., 100.),
            (3., 20., 100.),
            (0., 0., 500.),
            (f32::NAN, 0., 50.),
        ] {
            assert_eq!(mobile_track(x, 0., z, ms, Velocity::default()).history, 0);
        }
    }
}
