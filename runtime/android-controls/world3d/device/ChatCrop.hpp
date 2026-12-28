#pragma once
#include <algorithm>
#include <cstdlib>
#include <cstdint>

namespace world3d {
// The compact game HUD places the chat history at the lower left of the
// 800 x 600 play area, above the hotbar. All viewport coordinates below
// have their origin at the lower left, the same as OpenGL scissor boxes.
struct ChatCrop {
    static constexpr int baseWidth=800,baseHeight=600,linesTop=338,linesBottom=516,linesWidth=482;
    int x=0,y=0,width=0,height=0,edge=0;
    int worldWidth=0,worldHeight=0,shift=0;
    static int scale(int v,int n,int d){return int((int64_t(v)*n+d/2)/d);}
    bool fit(int w,int h){
        *this={};
        if(w<240||h<180||w>16384||h>16384||std::abs(w*3-h*4)>4)return false;
        edge=std::clamp(scale(h,2,720),1,6);
        worldWidth=scale(w-2*edge,baseWidth,linesWidth);
        worldHeight=scale(worldWidth,baseHeight,baseWidth);
        width=std::min(w-2*edge,scale(worldWidth,linesWidth,baseWidth));
        height=scale(worldHeight,linesBottom-linesTop,baseHeight);
        x=(w-width)/2;
        y=scale(h,baseHeight-linesBottom,baseHeight);
        shift=scale(worldHeight,baseHeight-linesBottom,baseHeight);
        return x>=edge&&y>=edge&&x+width+edge<=w&&y+height+edge<=h;
    }
};
}
