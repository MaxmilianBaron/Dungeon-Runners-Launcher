use core::ffi::c_void;

// Coordinates in the original 800 x 600 UI. No text or references cross JNI.
#[no_mangle]
pub extern "system" fn Java_com_termux_x11_GameControls_loginField(
    _: *mut c_void,
    _: *mut c_void,
    x: i32,
    y: i32,
) -> u8 {
    ((590..729).contains(&x) && ((186..208).contains(&y) || (238..260).contains(&y))) as u8
}

// Sample both ends of the red Login button, clear of the caption.
#[no_mangle]
pub extern "system" fn Java_com_termux_x11_GameControls_loginButton(
    _: *mut c_void,
    _: *mut c_void,
    left: u32,
    right: u32,
) -> u8 {
    let red = |pixel: u32| {
        let r = (pixel >> 16) & 255;
        r >= 32 && r > 2 * ((pixel >> 8) & 255) && r > 2 * (pixel & 255)
    };
    (red(left) && red(right)) as u8
}

#[test]
fn keyboard_only_for_login_fields() {
    let p = core::ptr::null_mut();
    let field = |x, y| Java_com_termux_x11_GameControls_loginField(p, p, x, y);
    for y in [196, 248] {
        assert_eq!(field(658, y), 1);
        assert_eq!(field(589, y) | field(729, y), 0);
    }
    for y in [185, 208, 237, 260, 292, 560] {
        assert_eq!(field(658, y), 0);
    }
    let button = |a, b| Java_com_termux_x11_GameControls_loginButton(p, p, a, b);
    assert_eq!(button(0xff490000, 0xff430000), 1);
    assert_eq!(button(0xff490000, 0xff775544), 0);
    assert_eq!(button(0, 0), 0);
}
