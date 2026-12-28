#include <cassert>
#include <initializer_list>
#include <cstdio>
#include <cstdint>
using GLuint=unsigned;
enum { GL_ARRAY_BUFFER,GL_ELEMENT_ARRAY_BUFFER,GL_FLOAT,GL_UNSIGNED_BYTE,GL_TRUE,GL_FALSE };
static unsigned current[2],pointers,enabled;
static uintptr_t offsets[4];
void glBindBuffer(unsigned type,GLuint value){current[type]=value;}
void glEnableVertexAttribArray(unsigned i){enabled|=1u<<i;}
void glDisableVertexAttribArray(unsigned i){enabled&=~(1u<<i);}
void glVertexAttribPointer(unsigned i,int,int,int,unsigned,const void* ptr){
    offsets[i]=uintptr_t(ptr);++pointers;
}
#include "../device/SceneVertex.hpp"
int main(){
    using namespace world3d;
    SceneVertex state;
    Mesh m{};
    unsigned tests=0;
    for(unsigned format=0;format<1024;++format){
        if(!stride(format))continue;
        m.fvf=format;
        for(auto start:{payload,payload+32u,capacity+32u}){
            m.start=start;
            for(unsigned buffer:{1u,2u,3u}){
                const auto before=pointers;
                state.setVertex(m,buffer);
                assert(pointers>before&&current[0]==buffer&&current[1]==buffer);
                assert(offsets[0]==gpuOffset(m,0));
                assert(enabled==((format&16?2:0)|(format&64?4:0)|(format&0xf00?8:0)));
                const auto first=pointers;
                ++m.material;
                state.setVertex(m,buffer);
                assert(first==pointers);
                ++tests;
            }
        }
        const auto last=pointers;
        state=SceneVertex{};
        state.setVertex(m,3);
        assert(pointers>last);
    }
    assert(tests);
    std::printf("%u repeated bindings skipped, buffer changes and pass resets checked\n",tests);
}
