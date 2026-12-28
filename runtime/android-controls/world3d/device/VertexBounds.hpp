#pragma once
#include "Vector.hpp"
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif

namespace world3d {
#if defined(__ARM_NEON)
// Flip the mantissa and exponent of negative values. Signed integer order
// then follows IEEE value order. The same transform restores the bits.
// This also keeps subnormals intact on ARMv7 and moves every infinity and
// NaN outside the finite coordinate interval, including negative NaNs.
inline int32x4_t ordered(int32x4_t bits){
    auto sign=vreinterpretq_u32_s32(vshrq_n_s32(bits,31));
    return veorq_s32(bits,vreinterpretq_s32_u32(vshrq_n_u32(sign,1)));
}
inline Vec xyz(int32x4_t v){
    float32x4_t point=vreinterpretq_f32_s32(ordered(v));
    return {vgetq_lane_f32(point,0),vgetq_lane_f32(point,1),vgetq_lane_f32(point,2)};
}
// All accepted formats include at least one word after XYZ. The fourth
// component can be normal data, a color or padding and is never inspected.
inline bool positionRange(const Byte* src,U step,U count,Vec& low,Vec& high){
    if(!src||step<16||count<2)return false;
    auto one=[](const Byte* at){return ordered(vreinterpretq_s32_u8(vld1q_u8(at)));};
    int32x4_t a=one(src),b=a,c=one(src+step),d=c;
    for(U i=2;i<count;i+=2){
        int32x4_t u=one(src+i*step);
        a=vminq_s32(a,u);b=vmaxq_s32(b,u);
        if(i+1<count){
            int32x4_t v=one(src+(i+1)*step);
            c=vminq_s32(c,v);d=vmaxq_s32(d,v);
        }
    }
    low=xyz(vminq_s32(a,c));
    high=xyz(vmaxq_s32(b,d));
    return low.x>-1e7f&&low.y>-1e7f&&low.z>-1e7f&&high.x<1e7f&&high.y<1e7f&&high.z<1e7f;
}
#endif
} // namespace world3d
