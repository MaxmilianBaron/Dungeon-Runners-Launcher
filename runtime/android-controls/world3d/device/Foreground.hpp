#pragma once
#include "Vector.hpp"
#include <vector>

namespace world3d {
// The foreground fade in surface.frag is exactly zero in the intersection
// of these two half-spaces. Both inequalities are affine, so if all three
// corners are inside, clipping and perspective interpolation stay inside.
// Leave a margin on both planes and keep crossing triangles untouched.
struct Foreground {
    std::vector<uint16_t> keep;
    std::vector<Byte> mask;
    static constexpr U limit=16384;
    static bool transparent(Vec pos,Vec camera,Vec target,Vec ray,float len){
        Vec d=pos-camera;
        return pos.z>target.z-2.95f&&
               (d.x*ray.x+d.y*ray.y+d.z*ray.z)<.118f*len;
    }
    bool reduce(const Mesh& m,const Byte* vertices,Vec camera,Vec target){
        if(!vertices||m.source||!m.vertices||m.vertices>limit||
           m.triangles<8||m.triangles>limit||!finite(m.model))return false;
        U step=stride(m.fvf);
        if(step<12)return false;
        Vec ray=target-camera;
        float len=std::max(ray.length2(),1.f);
        if(!std::isfinite(len))return false;
        mask.resize(m.vertices);
        U hidden=0;
        for(U j=0;j<m.vertices;++j){
            Vec v;std::memcpy(&v,vertices+j*step,12);
            mask[j]=Byte(transparent(point(m.model,v),camera,target,ray,len));
            hidden+=mask[j];
        }
        if(hidden<3)return false;
        keep.clear();
        if(hidden==m.vertices)return true;
        const Byte* indices=vertices+m.vertices*step;
        for(U j=0;j<m.triangles;++j){
            uint16_t tri[3];std::memcpy(tri,indices+6*j,6);
            if(tri[0]>=m.vertices||tri[1]>=m.vertices||tri[2]>=m.vertices)return false;
            if(mask[tri[0]]&&mask[tri[1]]&&mask[tri[2]])continue;
            for(auto k:tri)keep.push_back(k);
        }
        return keep.size()/3u+3u<m.triangles;
    }
};
}
