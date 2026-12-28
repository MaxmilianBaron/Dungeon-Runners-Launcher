// Fixed-function D3D9 state used by the original game's world and HUD.
// Keep the two image layers in the order expected by the GLES shader.
pub(crate) const RAW: u32 = 1 << 31;
const BLEND: u32 = 1;
const ADD: u32 = 2;
const ALPHA: u32 = 4;
const MULTIPLY: u32 = 8192;
const COLOR_ADD: u32 = 16384;

// Resolve at the point where the renderer already visits each record.
// The original decoder is still usable with clients without raw packets.
#[inline]
pub fn flags(key: u32, blend: u32) -> u32 {
    if key & RAW == 0 {
        return key;
    }
    let mut result = 0;
    if key & 1 != 0 {
        let src = blend & 255;
        let dst = (blend >> 8) & 255;
        result |= BLEND;
        if dst == 2 {
            result |= ADD;
        }
        if dst == 3 || src == 9 {
            result |= MULTIPLY;
        }
    }
    if key & 34 == 2 {
        result |= ALPHA;
    }
    // Z, write and lighting are positive on D3D and disables on GLES.
    result |= ((!key >> 2) & 7) << 3;
    result |= ((key >> 6) & 3) << 11;
    result |= ((key >> 8) & 3) << 6;
    result |= match (blend >> 16) & 255 {
        5 => 256,
        6 => 512,
        7 => COLOR_ADD,
        _ => 0,
    };
    if (key >> 10) & 15 == 3 || (key >> 14) & 15 == 3 {
        result |= 1024;
    }
    result
}
