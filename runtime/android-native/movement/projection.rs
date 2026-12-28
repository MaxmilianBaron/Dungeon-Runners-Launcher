use crate::material::{flags, RAW};

#[repr(C)]
pub struct Panel {
    start: u32,
    count: u32,
    primitive: u32,
    format: u32,
    material: u32,
    mask: u32,
    blend: u32,
    tint: u32,
    left_top: u32,
    right_bottom: u32,
    flags: u32,
    combine: u32,
    matrix: [u32; 16],
}
const _: () = assert!(core::mem::size_of::<Panel>() == 112);

type Matrix = [f32; 16];
#[repr(C)]
#[derive(Clone, Copy, Default)]
struct Camera {
    view: Matrix,
    projection: Matrix,
    x: u32,
    y: u32,
    w: u32,
    h: u32,
}
const _: () = assert!(core::mem::size_of::<Camera>() == 144);

fn valid(m: &Matrix) -> bool {
    m.iter().all(|v| v.abs() <= 1e8)
}

// Keep D3D row-vector multiplication order, including both rounding steps.
fn product(a: &Matrix, b: &Matrix) -> Matrix {
    let mut out = [0.; 16];
    for row in 0..4 {
        for k in 0..4 {
            let s = a[row * 4 + k];
            for col in 0..4 {
                out[row * 4 + col] += s * b[k * 4 + col];
            }
        }
    }
    out
}

#[derive(Clone, Copy, Default)]
enum Viewport {
    #[default]
    Full,
    Region {
        sx: f32,
        sy: f32,
        dx: f32,
        dy: f32,
    },
}

impl Camera {
    // The viewport stays fixed across all model transforms for this camera.
    fn viewport(&self, width: u32, height: u32) -> Option<Viewport> {
        if self.w == 0
            || self.h == 0
            || self.w > width
            || self.h > height
            || self.x > width - self.w
            || self.y > height - self.h
            || !valid(&self.view)
            || !valid(&self.projection)
        {
            return None;
        }
        if self.w == width && self.h == height {
            return Some(Viewport::Full);
        }
        Some(Viewport::Region {
            sx: self.w as f32 / width as f32,
            sy: self.h as f32 / height as f32,
            dx: (2. * self.x as f32 + self.w as f32) / width as f32 - 1.,
            dy: 1. - (2. * self.y as f32 + self.h as f32) / height as f32,
        })
    }

    fn project(&self, world: &Matrix, viewport: Viewport) -> Option<Matrix> {
        if !valid(world) {
            return None;
        }
        let mut m = product(&product(world, &self.view), &self.projection);
        if let Viewport::Region { sx, sy, dx, dy } = viewport {
            for row in m.as_chunks_mut::<4>().0 {
                row[0] = sx * row[0] + dx * row[3];
                row[1] = sy * row[1] + dy * row[3];
            }
        }
        valid(&m).then_some(m)
    }
}

// The producer holds the page exclusively. The command tail and camera
// payload are disjoint. Offsets and cached transforms never cross frames.
#[no_mangle]
pub unsafe extern "C" fn mobile_hud(
    ptr: *mut Panel,
    n: u32,
    data: *const u8,
    base: u32,
    end: u32,
    width: u32,
    height: u32,
) -> u32 {
    if n == 0 {
        return 1;
    }
    if n > 4096 || ptr.is_null() || !ptr.is_aligned() {
        return 0;
    }
    let mut camera = Camera::default();
    let mut viewport = Viewport::Full;
    let mut previous = 0;
    let mut model = [0; 16];
    let mut result = [0; 16];
    for p in core::slice::from_raw_parts_mut(ptr, n as usize)
        .iter_mut()
        .rev()
    {
        let at = p.primitive >> 4;
        if at != 0 {
            if data.is_null()
                || at < base
                || at & 3 != 0
                || p.start > end
                || at + core::mem::size_of::<Camera>() as u32 > p.start
            {
                return 0;
            }
            if previous != at || model != p.matrix {
                if previous != at {
                    camera = data
                        .add((at - base) as usize)
                        .cast::<Camera>()
                        .read_unaligned();
                    let Some(region) = camera.viewport(width, height) else {
                        return 0;
                    };
                    viewport = region;
                    previous = at;
                }
                model = p.matrix;
                let Some(m) = camera.project(&model.map(f32::from_bits), viewport) else {
                    return 0;
                };
                result = m.map(f32::to_bits);
            }
            p.primitive &= 15;
            p.matrix = result;
        }
        p.flags = flags(p.flags, p.blend);
        if p.format == 0x242
            && p.count == 4
            && p.material != 0
            && p.material & RAW == 0
            && p.mask & RAW != 0
        {
            core::mem::swap(&mut p.material, &mut p.mask);
        }
    }
    1
}
