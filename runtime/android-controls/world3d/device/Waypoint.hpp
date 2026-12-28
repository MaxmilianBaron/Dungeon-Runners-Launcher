#pragma once
#include "Figure.hpp"

namespace world3d {
// A glow circle shares an image with its static base and the suspended
// crystal. Require the complete placement before lighting the surrounding surface.
struct Waypoint {
    Vec center{};
    RectF rect{};
    float opacity=0;
    bool match(const Matrix& vp,Vec eye,U image,Vec light,const std::vector<Piece>& pieces,const Mesh* meshes){
        opacity=0;
        if(!image||!meshes)return false;
        U floors=0,tips=0,rings=0;
        for(U j=0;j<pieces.size();++j){
            const auto& m=meshes[j];
            if(m.source||m.material!=image)continue;
            const auto& piece=pieces[j];
            if(!piece.visible||piece.actor)continue;
            const auto& v=piece.bounds;
            Vec size=v.size(),from=v.center()-light;
            if(from.x*from.x+from.y*from.y>1.44f)continue;
            float narrow=std::min(size.x,size.y),wide=std::max(size.x,size.y);
            if(m.flags&Blend){
                if((m.flags&NoWrite)&&size.z<1.6f&&size.z>.01f&&narrow>=20&&wide<=39&&
                   from.z>.5f&&from.z<3.6f){
                    ++rings;
                    center={light.x,light.y,v.center().z};
                }
            }else if(size.z>9&&size.z<12&&narrow>=13&&wide<16&&from.z> -5&&from.z< -2){
                ++floors;
            }else if(size.z>43&&size.z<51&&narrow>=11&&wide<24&&from.z>22&&from.z<37){
                ++tips;
            }
        }
        if(floors!=1||tips!=1||rings!=1)return false;
        float range=std::sqrt((eye-center).length2());
        if(!(range>28.f&&range<450.f))return false;
        // Bound every sparkle and the soft glow using a conservative volume.
        // Screen-facing corners lie within a 19-unit radius of their centre.
        const Matrix identity={{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1}};
        Piece box;
        box.projectTo(vp,{center-Vec{19,19,10},center+Vec{19,19,31}},identity);
        if(!box.visible)return false;
        rect=box.rect;
        opacity=std::clamp((range-28.f)/52.f,0.f,1.f)*std::min((450.f-range)/190.f,1.f);
        return opacity>.01f;
    }
};
}
