use core::ffi::c_void;

// ABI 1. UTF-16 offsets into the Android username editor. Return a half-open
// replacement range (start << 16 | end), or -1 for a stale selection.
#[no_mangle]
pub extern "system" fn Java_com_termux_x11_LoginKeyboard_editRange(
    _: *mut c_void,
    _: *mut c_void,
    len: i32,
    a: i32,
    b: i32,
    erase: u8,
) -> i32 {
    if !(0..=128).contains(&len) || !(0..=len).contains(&a) || !(0..=len).contains(&b) {
        return -1;
    }
    let start = if erase != 0 && a == b && a > 0 {
        a - 1
    } else {
        a.min(b)
    };
    (start << 16) | a.max(b)
}

#[test]
fn username_selection_and_backspace() {
    let p = core::ptr::null_mut();
    let range = |a, b, d| Java_com_termux_x11_LoginKeyboard_editRange(p, p, 4, a, b, d);
    assert_eq!(range(0, 4, 0), 4);
    assert_eq!(range(4, 0, 1), 4);
    assert_eq!(range(2, 2, 1), 65538);
    assert_eq!(range(2, 2, 0), 131074);
    assert_eq!(range(0, 0, 1), 0);
    assert_eq!(range(-1, 4, 0), -1);
    assert_eq!(range(0, 5, 0), -1);
}

// ABI 1: a printable ASCII key, or zero for an invalid index. No input is retained.
#[no_mangle]
pub extern "system" fn Java_com_termux_x11_LoginKeyboard_keyAt(
    _: *mut c_void,
    _: *mut c_void,
    page: u32,
    index: u32,
) -> u32 {
    let keys: &[u8] = match page {
        0 => b"1234567890qwertyuiopasdfghjklzxcvbnm",
        1 => b"1234567890QWERTYUIOPASDFGHJKLZXCVBNM",
        2 => br##"!@#$%^&*()-_=+[]{}<>/\|:;'"~`.,?@#&!"##,
        _ => return 0,
    };
    keys.get(index as usize).copied().unwrap_or(0) as u32
}

#[test]
fn keyboard_covers_printable_keys() {
    let p = core::ptr::null_mut();
    for c in 33..=126 {
        assert!((0..3).any(
            |page| (0..36).any(|i| Java_com_termux_x11_LoginKeyboard_keyAt(p, p, page, i) == c)
        ));
    }
    assert_eq!(Java_com_termux_x11_LoginKeyboard_keyAt(p, p, 3, 0), 0);
    assert_eq!(
        Java_com_termux_x11_LoginKeyboard_keyAt(p, p, 0, u32::MAX),
        0
    );
}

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
