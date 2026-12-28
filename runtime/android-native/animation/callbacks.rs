//! ARM callbacks for the original animation and material loops. The runtime
//! owns the mapped counters. It publishes the fully initialized page once
//! and keeps it alive until process exit.
use super::{effect_expand, effect_prefix, loop_time, track_lower_bound, uniform_sample};
use core::{
    ptr,
    sync::atomic::{AtomicPtr, AtomicU32, Ordering},
};

#[repr(C)]
struct Counters {
    runtime: [AtomicU32; 11],
    expanded: AtomicU32,
    bins: [AtomicU32; 4],
    prefix_off: AtomicU32,
    calls: AtomicU32,
    entries: AtomicU32,
    registers: AtomicU32,
    tracks: [AtomicU32; 2],
    uniform: [AtomicU32; 4],
    loops: AtomicU32,
}

static PAGE: AtomicPtr<Counters> = AtomicPtr::new(ptr::null_mut());

#[no_mangle]
unsafe extern "C" fn dr_bind_counters(page: *mut Counters) {
    PAGE.store(page, Ordering::Release);
}

#[inline(always)]
fn current() -> Option<&'static Counters> {
    // dr_bind_counters is called after mmap and no unmap takes place.
    unsafe { PAGE.load(Ordering::Acquire).as_ref() }
}

#[inline(always)]
fn add(counter: &AtomicU32, value: u32) {
    if value != 0 {
        counter.fetch_add(value, Ordering::Relaxed);
    }
}

#[no_mangle]
unsafe extern "C" fn uniform_frame(_: *mut u8, stack: *mut u8, channel: u32) -> i32 {
    if let Some(counter) = current().and_then(|p| p.uniform.get(channel as usize)) {
        add(counter, 1);
    }
    uniform_sample(stack, channel)
}

#[no_mangle]
unsafe extern "C" fn loop_floor(_: *mut u8, stack: *const u8, layout: u32) -> u32 {
    if let Some(page) = current() {
        add(&page.loops, 1);
    }
    loop_time::dr_loop_time(stack, layout)
}

#[inline(always)]
unsafe fn find<const STRIDE: u32>(base: *const u8, count: i32, time: *const f32) -> *const u8 {
    if let Some(page) = current() {
        add(&page.tracks[usize::from(STRIDE == 20)], 1);
    }
    track_lower_bound(base, count, time, STRIDE)
}

#[no_mangle]
unsafe extern "C" fn track16(
    _: *mut u8,
    base: *const u8,
    count: i32,
    time: *const f32,
) -> *const u8 {
    find::<16>(base, count, time)
}

#[no_mangle]
unsafe extern "C" fn track20(
    _: *mut u8,
    base: *const u8,
    count: i32,
    time: *const f32,
) -> *const u8 {
    find::<20>(base, count, time)
}

#[no_mangle]
unsafe extern "C" fn mobile_expand(
    ctx: *mut u8,
    frame: *const u32,
    dst: *mut f64,
    width: u32,
) -> *mut f64 {
    let end = effect_expand(ctx, frame, dst, width);
    if let Some(page) = current() {
        let n = (end as usize).wrapping_sub(dst as usize) as u32 >> 5;
        add(&page.expanded, n);
        let aligned = dst.is_aligned() && frame.sub(1).read_unaligned() & 3 == 0;
        add(&page.bins[usize::from(aligned) * 2 + usize::from(n > 1)], 1);
    }
    end
}

#[no_mangle]
unsafe extern "C" fn mobile_prefix(
    _: *mut u8,
    frame: *mut u32,
    pass: *const u8,
    effect: *const u8,
) {
    let Some(page) = current() else { return };
    if page.prefix_off.load(Ordering::Relaxed) != 0 {
        return;
    }
    let first = frame.add(3).read_unaligned();
    let n = effect_prefix(frame, pass, effect);
    add(&page.calls, 1);
    add(
        &page.entries,
        frame.add(3).read_unaligned().wrapping_sub(first),
    );
    add(&page.registers, n);
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn matches_the_shared_page() {
        use core::mem::{offset_of, size_of};
        assert_eq!(size_of::<Counters>(), 27 * 4);
        assert_eq!(offset_of!(Counters, expanded), 11 * 4);
        assert_eq!(offset_of!(Counters, prefix_off), 16 * 4);
        assert_eq!(offset_of!(Counters, tracks), 20 * 4);
        assert_eq!(offset_of!(Counters, uniform), 22 * 4);
        assert_eq!(offset_of!(Counters, loops), 26 * 4);
    }
}
