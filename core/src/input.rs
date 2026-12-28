//! Map the virtual stick directly to the four keys consumed by the original client.
//! Keep hysteresis when crossing axes or returning to the dead zone.
#[inline]
pub fn directions(x: f32, y: f32, held: u32) -> u32 {
    let moving = held != 0;
    if !x.is_finite() || !y.is_finite() || x * x + y * y < if moving { 0.04 } else { 0.0784 } {
        return 0;
    }
    let threshold = |active| {
        if active {
            0.363970
        } else if moving {
            0.466308
        } else {
            0.414214
        }
    };
    let horizontal = x.abs() >= y.abs() * threshold(held & 12 != 0);
    let vertical = y.abs() >= x.abs() * threshold(held & 3 != 0);
    let mut keys = 0;
    if horizontal {
        keys |= if x < 0.0 { 4 } else { 8 };
    }
    if vertical {
        keys |= if y < 0.0 { 1 } else { 2 };
    }
    keys
}
/// The visual displacement and emitted keys are computed from the same
/// sample. The square root is needed only for a drag beyond the travel ring.
#[derive(Debug, Default, PartialEq, Eq)]
pub struct Stick {
    pub keys: u32,
    pub dx: i16,
    pub dy: i16,
}

fn pixel(v: f32) -> i16 {
    // Round half pixels toward positive infinity, as on Android.
    let whole = v as i16;
    let fraction = v - f32::from(whole);
    whole + i16::from(fraction >= 0.5) - i16::from(fraction < -0.5)
}

pub fn stick(x: f32, y: f32, width: u32, held: u32, sqrt: impl FnOnce(f32) -> f32) -> Stick {
    if !(1..=32768).contains(&width) {
        return Stick::default();
    }
    let span = width as f32;
    let radius = (span * 0.38).max(1.0);
    let mut x = (x - span * 0.5) / radius;
    let mut y = (y - span * 0.5) / radius;
    let squared = x * x + y * y;
    if !squared.is_finite() {
        return Stick::default();
    }
    if squared > 1.0 {
        let length = sqrt(squared);
        x /= length;
        y /= length;
    }
    Stick {
        keys: directions(x, y, held),
        dx: pixel(x * span * 0.24),
        dy: pixel(y * span * 0.24),
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn stick_center_and_long_drag() {
        let unused = |_| panic!("unexpected square root");
        assert_eq!(stick(107., 107., 214, 4, unused), Stick::default());
        assert_eq!(
            stick(145., 107., 214, 0, unused),
            Stick {
                keys: 8,
                dx: 24,
                dy: 0
            }
        );
        assert_eq!(
            stick(535., 107., 214, 0, |_| 428. / (214. * 0.38)),
            Stick {
                keys: 8,
                dx: 51,
                dy: 0
            }
        );
        assert_eq!(stick(f32::NAN, 0., 214, 8, unused), Stick::default());
        assert_eq!(stick(0., 0., 0, 8, unused), Stick::default());
        assert_eq!((pixel(-5.5), pixel(5.5)), (-5, 6));
    }
    #[test]
    fn dead_zone_and_corners() {
        assert_eq!(directions(0.25, 0., 0), 0);
        assert_eq!(directions(0.25, 0., 8), 8);
        assert_eq!(directions(0.19, 0., 8), 0);
        assert_eq!(directions(-1., 1., 0), 6);
        assert_eq!(directions(1., -1., 0), 9);
        assert_eq!(directions(f32::NAN, 0., 8), 0);
        assert_eq!(directions(0., f32::INFINITY, 2), 0);
        assert_eq!(directions(1., 0.4, 8), 8);
        assert_eq!(directions(1., 0.4, 10), 10);
    }
}
