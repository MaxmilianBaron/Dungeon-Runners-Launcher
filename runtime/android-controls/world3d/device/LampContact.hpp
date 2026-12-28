#pragma once
#include "Figure.hpp"

namespace world3d {
// A suspended light can have a stationary base, drawn separately below the
// moving part. Use it only when material, vertical axis and scale all agree.
struct LampContact {
    static Vec resolve(Vec position,float range,U material,
                       const std::vector<Piece>& pieces,const Mesh* meshes){
        if(range<=27.f||!material)return position;
        Vec resolved=position;
        float best=range*.30f;
        const float foot=position.z-1.5f;
        for(size_t j=0;j<pieces.size();++j){
            const Mesh& m=meshes[j];
            if(m.material!=material||m.source||m.flags&(Blend|NoWrite|NoDepth|Shadow))continue;
            const auto& p=pieces[j];
            if(!p.visible||p.actor)continue;
            const Volume& b=p.bounds;
            if(b.hi.z<foot-.30f*range||b.hi.z>foot+.25f*range)continue;
            Vec size=b.size();
            float width=std::min(size.x,size.y);
            if(width<range*.28f||std::max(size.x,size.y)>range*.75f||
               size.z<range*.08f||size.z>range*.60f)continue;
            Vec candidate=b.center();
            const Vec offset=candidate-position;
            float radius=std::min(1.2f,.12f*width);
            if(offset.x*offset.x+offset.y*offset.y>radius*radius)continue;
            candidate.z=b.lo.z+range*.29f;
            float shift=position.z-candidate.z;
            if(shift>0.f&&shift<=best){
                best=shift;
                resolved=candidate;
            }
        }
        return resolved;
    }
};
}
