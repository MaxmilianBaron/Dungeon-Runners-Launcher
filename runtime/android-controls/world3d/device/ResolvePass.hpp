#pragma once
#include <d3d9.h>
#include <cstdint>
namespace world3d {
// The original client builds an extra render texture followed by one
// full-screen resolve. GLES draws the actors itself. Learn the specific
// resource and consumer before folding any of its redundant draws. A
// replacement surface, new zone or original HUD always starts cold.
struct ResolvePass {
    struct Token { U seed,serial; };
    static constexpr GUID id={0x64294940,0x026d,0x4ab7,{0xaa,0x23,0x77,0x2d,0x23,0x91,0x23,0x0d}};
    struct Step {
        U key=0,zone=0,stamp=0,flags=0,color=0;
        U commands=0,saved=0;
        uintptr_t texture=0;
        bool inside=false,clear=false,bound=false,resolved=false;
        U failure=0;
    } now,prior;
    static constexpr U warmup=3, recovery=32;
    U serial=0,streak=0,blocked=0,seed=0,failures=0,resumed=0,failedKey=0;
    bool cooling()const{return blocked&&blocked==now.key;}
    void start(U zone,U stamp,U cookie,bool direct){
        if(seed!=cookie||prior.zone!=zone){prior={};streak=0;blocked=failures=failedKey=0;}
        now={};now.zone=zone;now.stamp=stamp;seed=cookie;
        if(!direct||!zone||prior.zone!=zone||prior.stamp+1!=stamp)streak=0;
        if(!direct||!zone||!cookie)reject(1);
    }
    void reject(U why){if(!now.failure)now.failure=why;}
    static bool resolve(U layout,U stride,D3DPRIMITIVETYPE kind,U n){
        return layout==0x104&&stride==24&&kind==D3DPT_TRIANGLESTRIP&&n==2;
    }
    U identity(IDirect3DBaseTexture9* tx,bool assign){
        Token t{};DWORD len=sizeof(t);
        if(SUCCEEDED(tx->GetPrivateData(id,&t,&len))&&len==sizeof(t)&&t.seed==seed&&t.serial)
            return t.serial;
        if(!assign)return 0;
        if(!++serial)++serial;
        t={seed,serial};
        return SUCCEEDED(tx->SetPrivateData(id,&t,sizeof(t),0))?t.serial:0;
    }
    void target(IDirect3DSurface9* to,bool aux,U width,U height){
        now.inside=false;
        if(!aux||now.failure)return;
        D3DSURFACE_DESC info{};
        if(!to||now.key||FAILED(to->GetDesc(&info))||!width||!height||
           width!=info.Width||height!=info.Height||width==height||
           info.Format!=D3DFMT_A8R8G8B8||!(info.Usage&D3DUSAGE_RENDERTARGET)){
            reject(2);return;
        }
        IDirect3DTexture9* tx=nullptr;
        if(FAILED(to->GetContainer(IID_IDirect3DTexture9,reinterpret_cast<void**>(&tx)))||!tx){
            reject(3);return;
        }
        now.key=identity(tx,true);
        // Only compare the value in this frame. Object lifetime is proved
        // independently by the token on each binding. Never hold a COM ref.
        now.texture=reinterpret_cast<uintptr_t>(static_cast<IDirect3DBaseTexture9*>(tx));
        tx->Release();
        if(!now.key){reject(4);return;}
        now.inside=true;
    }
    void cleared(U rects,DWORD flags,D3DCOLOR color){
        if(!now.inside||now.failure)return;
        if(rects||now.commands||!(flags&D3DCLEAR_TARGET)){reject(5);return;}
        now.clear=true;now.flags=flags;now.color=color;
    }
    void bound(DWORD index,IDirect3DBaseTexture9* tx){
        if(now.failure||!tx||now.texture!=reinterpret_cast<uintptr_t>(tx))return;
        if(index||now.bound||now.inside||identity(tx,false)!=now.key){reject(6);return;}
        now.bound=true;
    }
    void sample(IDirect3DBaseTexture9* tx,bool full){
        if(!tx||now.failure||now.texture!=reinterpret_cast<uintptr_t>(tx))return;
        if(!full||now.resolved||!now.bound||now.inside){reject(7);return;}
        now.resolved=true;
    }
    bool mesh(D3DPRIMITIVETYPE kind,bool indexed,U layout,bool isWorld){
        if(!now.inside||now.failure)return false;
        if(!now.clear||!indexed||kind!=D3DPT_TRIANGLELIST||layout!=0x112||!isWorld){reject(8);return false;}
        ++now.commands;
        if(streak<warmup||cooling()||!matches())return false;
        ++now.saved;
        return true;
    }
    bool matches()const{
        return prior.key==now.key&&prior.texture==now.texture&&
               prior.color==now.color&&prior.flags==now.flags;
    }
    // A changed use must never publish an incomplete image. The next frame
    // will run the full original pass. After a temporary failure require
    // a longer, uninterrupted sequence of fully validated original passes.
    // Repeatedly switching resources stay on the original path for this zone.
    bool finish(bool good){
        if(!good)reject(9);
        if(!(now.resolved&&now.commands&&now.clear&&!now.inside))reject(10);
        if(now.failure){
            streak=0;
            if(now.saved){
                if(failedKey!=now.key)failures=0;
                failedKey=now.key;
                blocked=now.key;++failures;
            }
        }else{
            if(!matches())streak=1;
            else if(streak<recovery)++streak;
            if(cooling()&&failures<2&&streak>=recovery){
                ++resumed;streak=warmup;
                // Keep the key and failure count until the epoch changes.
                // A second surprise disables folding for the rest of the zone.
                blocked=0;
            }
        }
        prior=now;
        return !now.saved||!now.failure;
    }
};
}
