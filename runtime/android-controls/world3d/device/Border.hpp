#pragma once
#include "Figure.hpp"

namespace world3d {
// Static room surfaces only need a visibility mask. Reuse world corners until
// the template selection changes. Do not compute a second bounding volume,
// or screen Y coordinates that will never be used by the edge scissor.
struct Border {
    Vec positions[8]{};
    void set(const Matrix& model,const Volume& object){
        for(int i=0;i<8;i++)positions[i]=point(model,object.corner(i));
    }
    static constexpr unsigned seen=1,left=2,right=4;
    unsigned projectTo(const Matrix& view,float ratio)const{
        unsigned outside=63;
        unsigned sides=seen;
        const float a=(1.f-ratio)*.5f,b=(1.f+ratio)*.5f;
        for(const auto& pos:positions){
            Vec c=project(view,pos);
            outside&=((c.x< -c.z)?1:0)|((c.x>c.z)?2:0)|((c.y< -c.z)?4:0)|
                     ((c.y>c.z)?8:0)|((c.z<.1f)?16:0)|((c.z>10000.f)?32:0);
            if(c.z<=.1f)sides=left|right|seen;
            else{
                // Retain the same rounding at the boundary as the regular
                // actor bounds. A single pixel can be visible on narrow phones.
                float x=.5f+.5f*c.x/c.z;
                if(x<a)sides|=left;
                if(x>b)sides|=right;
            }
            if(!outside&&sides==(left|right|seen))break;
        }
        return outside?0u:sides;
    }
};
}
