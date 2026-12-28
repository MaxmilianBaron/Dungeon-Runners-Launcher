#include "../device/UploadScratch.hpp"
#include <cassert>
#include <cstdio>
using namespace world3d;
int main(){
    for(unsigned age:{2u,7u,22u}){
        UploadScratch<unsigned char> packed,dds;
        UploadScratch<uint32_t> rgba;
        const uint32_t first=UINT32_MAX-1;
        packed.resize(512*1024,first);
        dds.resize(1024*1024,first);
        rgba.resize(1024*1024,first);
        for(unsigned i=1;i<age;i++){
            const uint32_t frame=first+i;
            packed.resize(256,frame);
            rgba.resize(64*64,frame);
            assert(!packed.retire(frame,age)&&!dds.retire(frame,age)&&!rgba.retire(frame,age));
        }
        const uint32_t now=first+age;
        dds.resize(1024*1024,now);
        dds.data()[0]=123;
        const auto released=packed.retire(now,age)+rgba.retire(now,age);
        assert(released>=4608&&!dds.retire(now,age)&&dds.data()[0]==123);
        assert(!packed.retire(now,age)&&!rgba.retire(now,age));
        rgba.resize(256*256,now);
        assert(!rgba.retire(now+age,age));
        assert(dds.retire(now+age,age)>=1024);
        std::printf("age=%u frames, released %u KiB; active DDS and small HUD retained, rollover passed\n",age,released);
    }
}
