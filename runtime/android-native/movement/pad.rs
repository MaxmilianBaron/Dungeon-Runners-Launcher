#![no_std]
mod indices;
mod login;
mod material;
mod pace;
mod projection;
mod residency;
mod scene;
mod skin;
mod track;
mod world;

#[path = "../../../core/src/input.rs"]
mod input;
#[path = "../../../core/src/package.rs"]
mod package;
mod package_ffi;
#[path = "../../../core/src/profile.rs"]
mod profile;

use core::ffi::c_void;

extern "C" {
    fn sqrtf(value: f32) -> f32;
}

// One JNI result per motion event. Signed offsets occupy the low 32 bits.
#[no_mangle]
pub extern "system" fn Java_com_termux_x11_GameMovement_sample(
    _: *mut c_void,
    _: *mut c_void,
    x: f32,
    y: f32,
    width: u32,
    held: u32,
) -> u64 {
    let point = input::stick(x, y, width, held, |square| unsafe { sqrtf(square) });
    (u64::from(point.keys) << 32) | (u64::from(point.dy as u16) << 16) | u64::from(point.dx as u16)
}

// JNI only transports primitives. Nothing is retained between calls.
#[no_mangle]
pub extern "system" fn Java_com_termux_x11_GameMovement_directions(
    _: *mut c_void,
    _: *mut c_void,
    x: f32,
    y: f32,
    held: u32,
) -> u32 {
    input::directions(x, y, held)
}

#[no_mangle]
pub extern "system" fn Java_com_aardvarkland_dungeonrunners_ClientCore_installed(
    _: *mut c_void,
    _: *mut c_void,
    api: u32,
    offered: u32,
    packaged: u32,
    page_size: u32,
) -> u32 {
    profile::installed(api, offered, packaged, page_size)
}
