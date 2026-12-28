#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d9.h>
#include "../device/PipelineBindings.hpp"
#include <initializer_list>
#include <cassert>
using namespace world3d;
int main(){
    Bindings state;
    for(U mode : {0u,U(NativeMaterials)}){
        state.pipeline(mode);
        state.renderState(D3DRS_TEXTUREFACTOR,0xff123456);
        assert(state.packet.mode==mode && state.state[D3DRS_TEXTUREFACTOR]==0xff123456);
        auto check=[&](){
            const auto cached=state.pipeline(mode);
            state.packet.mode=~0u;
            const auto fresh=state.pipeline(mode);
            assert(cached.flags==fresh.flags && cached.blend==fresh.blend &&
                   cached.combine==fresh.combine && cached.mode==fresh.mode);
        };
        for(DWORD v : {0ul,1ul,2ul,3ul,4ul,5ul,8ul,0x12345678ul}){
            for(U k=0;k<256;k++){state.renderState(k,v);check();}
            for(U k=0;k<34;k++){state.textureStage(k,v);check();}
            for(U k=0;k<15;k++){state.sampling(k,v);check();}
        }
    }
}
