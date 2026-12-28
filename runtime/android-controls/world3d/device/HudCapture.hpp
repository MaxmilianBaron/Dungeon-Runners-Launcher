#pragma once
#include "HudStream.hpp"
#include "HudImageIndex.hpp"
#include "Capture.hpp"
#include "ResolvePass.hpp"
#include "FrameCosts.hpp"
namespace world3d {
// Only screen-space game UI in a connected, allowed world is eligible.
// Login, character selection, transfers and system dialogs stay with the client.
struct HudCapture {
    // Previews and offscreen map surfaces can have precisely the size of the
    // window. Only draw calls to the current swap chain belong to our HUD.
    static bool offscreen(IDirect3DDevice9* real,IDirect3DSurface9* target,UINT width,UINT height){
        if(!target)return false;
        D3DSURFACE_DESC info{};
        if(FAILED(target->GetDesc(&info))||info.Width!=width||info.Height!=height)return true;
        IDirect3DSurface9* display=nullptr;
        if(FAILED(real->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&display))||!display)return true;
        bool external=target!=display;
        display->Release();
        return external;
    }
    // Give the GPU surface a short lived identifier, not a retained reference.
    // COM pointers can be reused by an entirely different map after teleport.
    static constexpr GUID mapKey={0x6a25f22e,0x904d,0x40f9,{0xab,0xc5,0xa0,0x5e,0x6b,0x23,0xba,0x04}};
    struct Scratch {
        IDirect3DSurface9* copy=nullptr;
        U width=0,height=0,format=0;
        U identity=0,zone=0,copied=0;
        bool current=false,reused=false;
        // Pixels in a published slot stay immutable until that same slot
        // has been reacquired by the producer. Keep one stamp per slot.
        struct Stamp { U offset=0,key=0; };
        Stamp stored[slots]{},last{};
        void begin(U i){
            last=i<slots?stored[i]:Stamp{};
            if(i<slots)stored[i]={};
        }
        void release(){if(copy)copy->Release();copy=nullptr;}
        void destroy(){release();current=false;last={};for(auto& x:stored)x={};}
        bool matches(IDirect3DSurface9* source,U active,U time)const{
            U key=0;DWORD size=sizeof(key);
            return current&&active==zone&&time-copied<1000&&
                   SUCCEEDED(source->GetPrivateData(mapKey,&key,&size))&&size==sizeof(key)&&key==identity;
        }
        bool retained(IDirect3DTexture9* tx,U offset,const D3DSURFACE_DESC& info,U active,U time)const{
            if(!current||last.offset!=offset||last.key!=identity||width!=info.Width||
                    height!=info.Height||format!=U(info.Format))return false;
            IDirect3DSurface9* source=nullptr;
            if(FAILED(tx->GetSurfaceLevel(0,&source))||!source)return false;
            bool same=matches(source,active,time);
            source->Release();
            return same;
        }
        void touch(IDirect3DSurface9* target){
            if(!current||!target)return;
            U key=0;DWORD n=sizeof(key);
            if(SUCCEEDED(target->GetPrivateData(mapKey,&key,&n))&&key==identity)current=false;
        }
        ~Scratch(){destroy();}
        HRESULT read(IDirect3DDevice9* real,IDirect3DTexture9* tx,const D3DSURFACE_DESC& info,
                     D3DLOCKED_RECT* out,U active,U time,U& next){
            reused=false;
            if(width!=info.Width||height!=info.Height||format!=U(info.Format))destroy();
            bool loaded=copy!=nullptr;
            if(!copy){
                HRESULT hr=real->CreateOffscreenPlainSurface(info.Width,info.Height,info.Format,D3DPOOL_SYSTEMMEM,&copy,nullptr);
                if(FAILED(hr))return hr;
                width=info.Width;height=info.Height;format=info.Format;
            }
            IDirect3DSurface9* source=nullptr;
            HRESULT hr=tx->GetSurfaceLevel(0,&source);
            if(FAILED(hr))return hr;
            // Refresh on every observed write and at least once per
            // second even if a driver used an aliased surface view.
            bool recent=matches(source,active,time);
            reused=recent&&loaded;
            if(!reused){
                hr=real->GetRenderTargetData(source,copy);
                if(!recent){
                    identity=++next;
                    if(!identity)identity=++next;
                    current=SUCCEEDED(hr)&&SUCCEEDED(source->SetPrivateData(mapKey,&identity,sizeof(identity),0));
                    zone=active;copied=time;
                }else if(FAILED(hr))current=false;
            }
            source->Release();
            if(FAILED(hr))return hr;
            return copy->LockRect(out,nullptr,D3DLOCK_READONLY);
        }
    };
    Scratch small,large;
    U serial=0,activeZone=0,reads=0,reuse=0,changes=0,micros=0;
    void change(){small.current=false;large.current=false;++changes;}
    void write(IDirect3DSurface9* target){
        small.touch(target);large.touch(target);
    }
    PanelWriter writer;
    D3DVIEWPORT9 viewport{};
    bool viewportKnown=false;
    bool cameraDirty=true;
    void reset(){small.destroy();large.destroy();}
    void releaseStaging(){small.release();large.release();}
    HudImageIndex images;
    U stamp=0,bytes=0,dynamic=0,unknown=0,draws=0;
    bool wanted=false,direct=false;
    void begin(const Capture& frame){
        cameraDirty=true;
        viewportKnown=false;
        writer.offset=0;
        stamp=frame.number;
        reads=reuse=micros=changes=0;
        images.clear();
        bytes=dynamic=unknown=draws=0;
        wanted=frame.ptr&&frame.accepted&&(frame.requested&CompositeHud);
        if(!wanted||activeZone!=frame.epoch){
            reset();activeZone=frame.epoch;
        }
        small.begin(frame.pipe.index);large.begin(frame.pipe.index);
        direct=wanted&&load(&frame.pipe.c->uiAccepted)==frame.epoch;
    }
    void reject(U code){
        if(!unknown)unknown=code;
    }
    U image(Capture& c,IDirect3DBaseTexture9* tx,IDirect3DDevice9* real){
        if(!tx)return 0;
        if(const auto* hit=images.find(tx))return hit->id;
        if(images.full()||tx->GetType()!=D3DRTYPE_TEXTURE){reject(1);return 0;}
        auto* tex=static_cast<IDirect3DTexture9*>(tx);
        D3DSURFACE_DESC info{};
        if(FAILED(tex->GetLevelDesc(0,&info))||
           !info.Width||!info.Height||info.Width>maxPixels||info.Height>maxPixels){reject(2);return 0;}
        U id=0;
        if(block(info.Format)){
            id=c.textures.image(c.pipe,tx,c.number);
            if(!id){reject(3);return 0;}
        }else{
            // The font and icon atlases can change without changing their COM
            // identity. Keep these pixels private to one frame and one zone.
            U row=pitch(info.Format,info.Width),n=row*info.Height;
            if(!row||n>2*MiB||dynamic>=maxDynamic||frameSpace(c.f)<sizeof(Image)+align4(n)){
                reject(4);return 0;
            }
            U offset=reservePixels(c.f,sizeof(Image)+n);
            if(!offset){reject(4);return 0;}
            U start=offset+sizeof(Image);
            D3DLOCKED_RECT lock{};
            Scratch* temporary=nullptr;
            bool retained=false;
            if(info.Usage&D3DUSAGE_RENDERTARGET){
                // The live minimap and world map are GPU destinations rather
                // than lockable game textures. Read only the finished image.
                temporary=info.Width<=256?&small:&large;
                store(&c.pipe.c->hudFormat,info.Width|(info.Height<<16));
                uint64_t t=FrameCosts::stamp();
                // The prefix and earlier reservations in this slot cannot
                // have touched the newly reserved tail range. Do not copy
                // map pixels back across the CPU twice on each game frame.
                retained=temporary->retained(tex,offset,info,c.epoch,c.f.time);
                if(!retained&&FAILED(temporary->read(real,tex,info,&lock,c.epoch,c.f.time,serial))){reject(10);return 0;}
                micros+=U(FrameCosts::stamp()-t);
                if(retained||temporary->reused)++reuse;else ++reads;
            }else if(FAILED(tex->LockRect(0,&lock,nullptr,D3DLOCK_READONLY))){reject(5);return 0;}
            Image t{start,n,info.Width,info.Height,row,U(info.Format),++dynamic,c.f.generation};
            if(!retained){
                auto unlock=[&](){if(temporary)temporary->copy->UnlockRect();else tex->UnlockRect(0);};
                if(!lock.pBits||lock.Pitch<int(row)||lock.Pitch>65536){unlock();reject(6);return 0;}
                auto* source=static_cast<const Byte*>(lock.pBits);
                if(U(lock.Pitch)==row)std::memcpy(c.ptr+start,source,n);
                else for(U j=0;j<t.height;++j)std::memcpy(c.ptr+start+j*row,source+j*lock.Pitch,row);
                unlock();
            }
            if(temporary&&temporary->current&&c.pipe.index<slots)
                temporary->stored[c.pipe.index]={offset,temporary->identity};
            std::memcpy(c.ptr+offset,&t,sizeof(t));
            id=dynamicId|offset;
            bytes+=n;
        }
        images.insert(tx,id);
        return id;
    }
    static U pack(LONG x,LONG y){return U(x)|(U(y)<<16);}
    void add(Capture& c,const Bindings& d,IDirect3DDevice9* real,
             D3DPRIMITIVETYPE kind,U n,const void* ptr,U step,IDirect3DBaseTexture9* const* binding,
             IDirect3DBaseTexture9* const* pendingMask){
        if(!wanted||unknown||!ptr||!n||stamp!=c.number)return;
        // A full-screen world resolve and projected ground effects do not
        // belong to the HUD. The compositor has already drawn the world.
        if(ResolvePass::resolve(d.fvf,step,kind,n))return;
        if(d.worldSpace()&&(d.fvf==0x152||d.fvf==0x142||d.fvf==0x112))return;
        if((kind!=D3DPT_TRIANGLELIST&&kind!=D3DPT_TRIANGLEFAN&&kind!=D3DPT_TRIANGLESTRIP)||
           !((d.fvf==0x142&&step==24)||(d.fvf==0x242&&step==32))||d.projection._44!=1.f){
            reject(0x10000000u|(U(kind)<<24)|(step<<16)|d.fvf);return;
        }
        auto& f=c.f;
        if(f.uiCount+f.count>=maxCalls||n>maxUiVertices){reject(7);return;}
        U m=kind==D3DPT_TRIANGLELIST?n*3:n+2;
        if(m>maxUiVertices){reject(8);return;}
        IDirect3DBaseTexture9* first=nullptr;
        if(binding)first=*binding;
        else if(FAILED(real->GetTexture(0,&first))){reject(11);return;}
        U material=image(c,first,real),mask=0;
        if(!binding&&first)first->Release();
        if(d.fvf==0x242&&d.secondOp!=D3DTOP_DISABLE){
            // The minimap uses a second UV set for the circular mask.
            // A deferred layer must be observed before the real device state.
            IDirect3DBaseTexture9* second=pendingMask?*pendingMask:nullptr;
            if(!pendingMask&&FAILED(real->GetTexture(1,&second))){reject(14);return;}
            if(second){
                mask=image(c,second,real);
                if(!pendingMask)second->Release();
            }
        }
        if(unknown||m*step>frameSpace(f)){reject(9);return;}
        if(!viewportKnown){
            if(FAILED(real->GetViewport(&viewport))){reject(12);return;}
            cameraDirty=true;
            viewportKnown=true;
        }
        const auto& v=viewport;
        RECT r{LONG(v.X),LONG(v.Y),LONG(v.X+v.Width),LONG(v.Y+v.Height)};
        if(d.state[D3DRS_SCISSORTESTENABLE]){
            RECT s{};
            if(SUCCEEDED(real->GetScissorRect(&s))){
                r.left=std::max(r.left,s.left);r.top=std::max(r.top,s.top);
                r.right=std::min(r.right,s.right);r.bottom=std::min(r.bottom,s.bottom);
                if(r.right<=r.left||r.bottom<=r.top)return;
            }
        }
        const auto& pipeline=d.pipeline(f.mode);
        Panel entry{f.length,m,U(kind),d.fvf,material,mask,pipeline.blend,d.state[D3DRS_TEXTUREFACTOR],
                    pack(r.left,r.top),pack(r.right,r.bottom),pipeline.flags,pipeline.combine,copyMatrix(d.world)};
        const bool native=c.requested&NativePanelTransform;
        if(native&&!cameraDirty&&writer.offset){
            // Same camera and viewport as the previous command in this frame.
            entry.primitive|=writer.offset<<4;
        }else{
            const PanelCamera camera{copyMatrix(d.view),copyMatrix(d.projection),v.X,v.Y,v.Width,v.Height};
            if(!writer.encode(entry,camera,c.ptr,f,m*step,native)){reject(13);return;}
            cameraDirty=false;
        }
#ifndef WORLD3D_NATIVE_WORLD
        entry.orderLayers();
#endif
        std::memcpy(c.ptr+f.length,ptr,m*step);
        f.length+=m*step;
        std::memcpy(c.ptr+panelAt(f.uiCount++),&entry,sizeof(entry));
        bytes+=m*step;++draws;
    }
    void publish(Capture& c){
        if(!wanted||!c.ptr||stamp!=c.number)return;
        auto& ctrl=*c.pipe.c;
        if(!unknown&&c.f.uiCount&&c.f.count)c.f.mode|=CompositeHud;
        else {c.f.uiCount=0;store(&ctrl.uiAccepted,0);}
        store(&ctrl.uiMissed,unknown);store(&ctrl.hudBytes,bytes);store(&ctrl.hudDynamic,dynamic);
        store(&ctrl.hudPanels,draws);store(&ctrl.hudImages,images.count);
        store(&ctrl.mapCopies,reads);store(&ctrl.mapReuse,reuse);store(&ctrl.mapUs,micros);store(&ctrl.mapChanges,changes);
    }
};
} // namespace world3d
