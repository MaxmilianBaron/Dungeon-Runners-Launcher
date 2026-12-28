#[path = "instances.rs"]
mod instances;

#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct Mesh {
    start: u32,
    vertices: u32,
    triangles: u32,
    format: u32,
    material: u32,
    flags: u32,
    tint: u32,
    reference: u32,
    identity: u32,
    source: u32,
    blend: u32,
    extra: u32,
    model: [u32; 16],
}
#[repr(C)]
#[derive(Default)]
pub struct Counts {
    kept: u32,
    triangles: u32,
    roles: [u32; 4],
}
fn mix(a: u32, b: u32) -> u32 {
    (a ^ b).wrapping_mul(16777619)
}

const MAX_CALLS: usize = 4096;
const _: () = assert!(core::mem::size_of::<Mesh>() == 112 && core::mem::size_of::<Counts>() == 24);

impl Mesh {
    fn bucket(&self) -> usize {
        let mut h = mix(mix(2166136261, self.start), self.material);
        for &v in &self.model[12..15] {
            h = mix(h, v);
        }
        ((h ^ (h >> 16)) as usize) & (MAX_CALLS - 1)
    }
    fn matches(&self, q: &Self) -> bool {
        self.start == q.start
            && self.material == q.material
            && self.format == q.format
            && self.vertices == q.vertices
            && self.triangles == q.triangles
            && self.blend == q.blend
            && self.flags == q.flags
            && self.tint == q.tint
            && self.reference == q.reference
            && self.extra == q.extra
            && self.model == q.model
    }
    fn classify(&mut self) {
        self.identity = mix(
            mix(
                mix(mix(self.material, self.format), self.vertices),
                self.triangles,
            ),
            self.identity,
        );
        self.source = match self.format {
            0x152 | 0x252 => 1,
            0x142 => 3,
            _ if (self.model[12] | self.model[13] | self.model[14]) & 0x7fff_ffff == 0 => 2,
            _ => 0,
        };
    }
}

// One traversal of the stream. Process owned index ranges before filtering,
// since a later material pass can reference the same geometry.
fn prepare(meshes: &mut [Mesh], mut resolve: impl FnMut(&Mesh) -> bool) -> Option<Counts> {
    let mut last = [0u16; MAX_CALLS];
    let mut counts = Counts::default();
    for i in 0..meshes.len() {
        let (prefix, tail) = meshes.split_at_mut(i);
        let m = &mut tail[0];
        if m.source != 0 && !resolve(m) {
            return None;
        }
        m.flags = crate::material::flags(m.flags, m.blend);
        let slot = &mut last[m.bucket()];
        // The last candidate always belongs to the compacted prefix.
        if m.format != 0x142 && *slot != 0 && m.matches(prefix.get(*slot as usize - 1)?) {
            continue;
        }
        m.classify();
        counts.roles[m.source as usize] += 1;
        counts.triangles = counts.triangles.wrapping_add(m.triangles);
        let dst = counts.kept as usize;
        if dst != i {
            *prefix.get_mut(dst)? = *m;
        }
        counts.kept += 1;
        *slot = counts.kept as u16;
    }
    Some(counts)
}

#[repr(C)]
pub struct Geometry {
    data: *mut u8,
    base: u32,
    end: u32,
    materials: u32,
    generated: u32,
    rebased: u32,
}

impl Mesh {
    fn stride(&self) -> Option<u32> {
        Some(match self.format {
            0x42 => 16,
            0x44 | 0x102 => 20,
            0x104 | 0x142 => 24,
            0x144 | 0x1c2 => 28,
            0x112 | 0x242 | 0x1c4 => 32,
            0x152 => 36,
            0x212 => 40,
            0x252 => 44,
            _ => return None,
        })
    }
}

impl Geometry {
    // All byte offsets are frame-relative. Only data[base..end] is writable.
    unsafe fn resolve(&mut self, mesh: &Mesh, cursor: &mut u32) -> bool {
        let Some(size) = mesh.stride() else {
            return false;
        };
        if mesh.start < *cursor
            || mesh.start & 3 != 0
            || mesh.material > self.materials
            || (mesh.extra & 4095) > self.materials
            || !(3..=65535).contains(&mesh.vertices)
            || !(1..=131072).contains(&mesh.triangles)
        {
            return false;
        }
        let count = mesh.triangles * 3;
        let bytes = count * if mesh.source == 3 { 4 } else { 2 };
        let Some(at) = mesh.start.checked_add(size * mesh.vertices) else {
            return false;
        };
        if at > self.end || bytes > self.end - at {
            return false;
        }
        let dest = self.data.add((at - self.base) as usize);
        let ok = if mesh.source == 3 {
            crate::indices::mobile_narrow_indices(dest.cast(), count, mesh.vertices, mesh.identity)
        } else {
            crate::indices::mobile_indices(
                dest.cast(),
                count,
                mesh.vertices,
                mesh.identity,
                mesh.source,
            )
        };
        if ok == 0 {
            return false;
        }
        *cursor = at + bytes;
        if mesh.source == 1 {
            self.generated += count;
        } else {
            self.rebased += count;
        }
        true
    }
}

// The caller owns disjoint mesh, output and optional geometry ranges.
// Null geometry selects the standalone material/compaction entry point.
#[no_mangle]
pub unsafe extern "C" fn mobile_prepare(
    ptr: *mut Mesh,
    n: u32,
    out: *mut Counts,
    geometry: *mut Geometry,
) -> u32 {
    if n == 0
        || n as usize > MAX_CALLS
        || ptr.is_null()
        || !ptr.is_aligned()
        || out.is_null()
        || !out.is_aligned()
        || !geometry.is_aligned()
    {
        return 0;
    }
    let meshes = core::slice::from_raw_parts_mut(ptr, n as usize);
    let result = if let Some(g) = geometry.as_mut() {
        if g.data.is_null() || g.base > g.end || g.base & 3 != 0 || g.end > i32::MAX as u32 {
            return 0;
        }
        g.generated = 0;
        g.rebased = 0;
        let mut cursor = g.base;
        prepare(meshes, |m| g.resolve(m, &mut cursor))
    } else {
        prepare(meshes, |_| true)
    };
    if let Some(counts) = result {
        out.write(counts);
        1
    } else {
        0
    }
}
