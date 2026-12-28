//! Batch identical opaque meshes without copying the scene or changing
//! painter order. All scratch space belongs to the calling frame.
use super::{Mesh, MAX_CALLS};
use core::slice;

const WINDOW: usize = 96;
const LIMIT: u8 = 32;
const CHECKS: u32 = 95_000;
const BYTE_BUDGET: u32 = 2 * 1024 * 1024;
const NO_DEPTH: u32 = 8;
const USE_TINT: u32 = 1024;
const BARRIER: u32 = 1 | 16 | 32768 | 65536;

#[repr(C)]
struct Piece {
    lo: [f32; 3],
    hi: [f32; 3],
    rect: [f32; 4],
    visible: u8,
    actor: u8,
    cover: u8,
}

impl Piece {
    fn draws(&self) -> bool {
        self.visible != 0 && self.cover == 0
    }

    fn independent(&self, b: &Self, flags: u32) -> bool {
        let [l, t, r, d] = self.rect;
        let [x, y, z, w] = b.rect;
        z < l
            || r < x
            || w < t
            || d < y
            || (flags & NO_DEPTH == 0
                && (0..3).any(|axis| {
                    self.hi[axis] + 1.0 < b.lo[axis] || b.hi[axis] + 1.0 < self.lo[axis]
                }))
    }
}

#[repr(C)]
struct Plan {
    mesh: *const Mesh,
    first: *const u8,
    src: *const u8,
    bank: *const u8,
    excluded: *const u8,
    size: *mut u8,
    next: *mut u32,
    candidates: *mut u32,
    count: u32,
    pitch: u32,
    capacity: u32,
    bank_size: u32,
    joined: u32,
    comparisons: u32,
    bytes: u32,
}

impl Plan {
    // The host validates each range against the actual frame before planning.
    unsafe fn bytes_at(&self, start: u32, len: u32) -> Option<&[u8]> {
        let (base, offset, end) = if start < self.capacity {
            (self.src, start, self.capacity)
        } else {
            (self.bank, start - self.capacity, self.bank_size)
        };
        if base.is_null() || offset.checked_add(len)? > end {
            return None;
        }
        Some(slice::from_raw_parts(
            base.add(offset as usize),
            len as usize,
        ))
    }

    unsafe fn same(&mut self, a: &Mesh, b: &Mesh) -> bool {
        if a.material != b.material
            || a.flags != b.flags
            || a.vertices != b.vertices
            || a.triangles != b.triangles
            || a.format != b.format
            || a.reference != b.reference
            || a.blend != b.blend
            || a.extra != b.extra
            || (a.flags & USE_TINT != 0 && a.tint != b.tint)
        {
            return false;
        }
        if a.start == b.start {
            return true;
        }
        let Some(stride) = a.stride() else {
            return false;
        };
        let length = a
            .vertices
            .saturating_mul(stride)
            .saturating_add(a.triangles.saturating_mul(6));
        if length > BYTE_BUDGET - self.bytes {
            return false;
        }
        self.bytes += length;
        match (
            self.bytes_at(a.start, length),
            self.bytes_at(b.start, length),
        ) {
            (Some(left), Some(right)) => left == right,
            _ => false,
        }
    }

    unsafe fn prepare(&mut self) {
        let n = self.count as usize;
        let first = self.first;
        let pitch = self.pitch as usize;
        let mesh = self.mesh;
        let links = self.candidates;
        let size = self.size;
        let piece = |i: usize| &*first.add(i * pitch).cast::<Piece>();
        let mut heads = [n; 256];
        let mut barrier = n;
        // Every stored successor is strictly greater than its index, or n.
        // A visible actor or translucent draw breaks all open chains.
        for i in (0..n).rev() {
            *links.add(i) = n as u32;
            let p = piece(i);
            if !p.draws() || (!self.excluded.is_null() && *self.excluded.add(i) != 0) {
                continue;
            }
            let m = &*mesh.add(i);
            if p.actor != 0 || m.source != 0 || m.flags & BARRIER != 0 {
                barrier = i;
                continue;
            }
            let hash = m
                .material
                .wrapping_mul(31)
                .wrapping_add(m.vertices.wrapping_mul(17))
                .wrapping_add(m.triangles);
            let head = &mut heads[hash as u8 as usize];
            if *head < barrier {
                *links.add(i) = *head as u32;
            }
            *head = i;
        }

        for i in 0..n {
            if self.comparisons >= CHECKS {
                break;
            }
            if *size.add(i) == 0 {
                continue;
            }
            let mut tail = i;
            let mut at = *links.add(i) as usize;
            while at < (i + WINDOW).min(n) && *size.add(i) < LIMIT && self.comparisons < CHECKS {
                let j = at;
                at = *links.add(j) as usize;
                if *size.add(j) == 0 {
                    continue;
                }
                self.comparisons += 1;
                let candidate = &*mesh.add(j);
                if !self.same(&*mesh.add(i), candidate) {
                    continue;
                }
                let blocked = (i + 1..j).any(|k| {
                    if *size.add(k) == 0 {
                        return false;
                    }
                    let other = piece(k);
                    if !other.draws() || other.actor != 0 {
                        return false;
                    }
                    self.comparisons += 1;
                    !piece(j).independent(other, candidate.flags | (*mesh.add(k)).flags)
                });
                if blocked {
                    continue;
                }
                *self.next.add(tail) = j as u32;
                tail = j;
                *size.add(i) += 1;
                *size.add(j) = 0;
                self.joined += 1;
            }
        }
    }
}

/// # Safety
/// The renderer owns the plan for this call. Provide count validated meshes,
/// equally many strided piece tails, disjoint writable link arrays and sizes
/// initialized to one. The optional exclusion mask has one byte per mesh.
#[no_mangle]
unsafe extern "C" fn mobile_instances(raw: *mut Plan) {
    let Some(plan) = raw.as_mut() else { return };
    plan.joined = 0;
    plan.comparisons = 0;
    plan.bytes = 0;
    if plan.count as usize > MAX_CALLS
        || (plan.pitch as usize) < core::mem::size_of::<Piece>()
        || plan.pitch % 4 != 0
        || plan.pitch > 65536
        || plan.first.is_null()
        || plan.mesh.is_null()
        || plan.next.is_null()
        || plan.size.is_null()
        || plan.candidates.is_null()
    {
        return;
    }
    plan.prepare();
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn touch_is_not_separation() {
        let a = Piece {
            lo: [0.; 3],
            hi: [1.; 3],
            rect: [0., 0., 1., 1.],
            visible: 1,
            actor: 0,
            cover: 0,
        };
        let mut b = Piece {
            lo: [2.; 3],
            hi: [3.; 3],
            rect: [1., 1., 2., 2.],
            ..a
        };
        assert!(!a.independent(&b, 0));
        b.lo[1] = 2.01;
        assert!(a.independent(&b, 0));
        assert!(!a.independent(&b, NO_DEPTH));
        b.rect[0] = 1.01;
        assert!(a.independent(&b, NO_DEPTH));
    }
}
