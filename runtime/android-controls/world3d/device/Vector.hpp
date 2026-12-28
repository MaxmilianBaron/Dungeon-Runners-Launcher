#pragma once
#include "Stream.hpp"

namespace world3d {
struct Vec {
    float x=0,y=0,z=0;
    Vec operator+(Vec b)const{return {x+b.x,y+b.y,z+b.z};}
    Vec operator-(Vec b)const{return {x-b.x,y-b.y,z-b.z};}
    Vec operator*(float f)const{return {x*f,y*f,z*f};}
    float length2()const{return x*x+y*y+z*z;}
};
inline Vec point(const Matrix &m, Vec p){
    const auto* a=m.a;
    return {p.x*a[0]+p.y*a[4]+p.z*a[8]+a[12],
            p.x*a[1]+p.y*a[5]+p.z*a[9]+a[13],
            p.x*a[2]+p.y*a[6]+p.z*a[10]+a[14]};
}
} // namespace world3d
