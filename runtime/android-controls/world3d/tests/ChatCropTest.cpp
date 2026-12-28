#include <cassert>
#include <cstdio>
#include "../device/ChatCrop.hpp"

using namespace world3d;
int main(){
    ChatCrop area;
    assert(!area.fit(0,0)&&!area.fit(100,75)&&!area.fit(1600,720));
    unsigned checks=0;
    for(int h=180;h<=4096;++h){
        int w=ChatCrop::scale(h,4,3);
        assert(area.fit(w,h));
        assert(area.x>=area.edge&&area.y>=area.edge);
        assert(area.x+area.width+area.edge<=w);
        assert(area.y+area.height+area.edge<=h);
        assert(area.worldWidth>=w*1.6f&&area.worldWidth<w*1.67f);
        assert(std::abs(area.y-ChatCrop::scale(h,84,600))<=1);
        assert(std::abs(area.height-ChatCrop::scale(area.worldHeight,178,600))<=1);
        assert(area.y>ChatCrop::scale(h,72,600));
        for(int p=0;p<=178;p++){
            int y=ChatCrop::scale(area.worldHeight,84+p,600)-area.shift;
            assert(y>=0&&y<=area.height+1);
            ++checks;
        }
    }
    assert(area.fit(960,720)&&area.width==956&&area.height==353&&area.y==101);
    printf("Chat: %u line offsets, above hotbar, %d x %d pixels at 720p\n",checks,area.width,area.height);
}
