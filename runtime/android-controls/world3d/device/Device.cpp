// Android only. Keep the original application in charge of online state,
// animation, visibility, item appearance and UI hit tests. Submit its current
// scene to the native 3D renderer after a complete frame is available.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#ifdef WORLD3D_HIT_TEST
#include <commctrl.h>
#endif
#include <d3d9.h>
#include <new>
#include "HudCapture.hpp"
#include "MapTile.hpp"
#include "StateBatch.hpp"
#include "LightBlock.hpp"
#include "FrameCosts.hpp"
#include "SystemGraphics.inl"

namespace {
using namespace world3d;
#ifdef WORLD3D_HIT_TEST
// WindowFromPoint can send WM_NCHITTEST back into the game's mouse handler.
// Only break synchronous recursion for the same window and coordinates.
LRESULT CALLBACK mouseQuery(HWND window,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR){
    if(msg==WM_NCDESTROY)RemoveWindowSubclass(window,mouseQuery,id);
    if(msg!=WM_NCHITTEST)return DefSubclassProc(window,msg,wp,lp);
    struct Hit { HWND window; LPARAM point; Hit* outer; };
    static thread_local Hit* active=nullptr;
    for(auto* h=active;h;h=h->outer)
        if(h->window==window&&h->point==lp)return DefWindowProcW(window,msg,wp,lp);
    Hit hit{window,lp,active};
    active=&hit;
    auto answer=DefSubclassProc(window,msg,wp,lp);
    active=hit.outer;
    return answer;
}
void watchMouse(HWND window){
    wchar_t kind[32];
    if(!window||GetWindowThreadProcessId(window,nullptr)!=GetCurrentThreadId()||
       !GetClassNameW(window,kind,32)||lstrcmpW(kind,L"DRMainWindow"))return;
    HMODULE module=nullptr;
    if(GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,
                          reinterpret_cast<LPCWSTR>(&mouseQuery),&module))
        SetWindowSubclass(window,mouseQuery,1,0);
}
#endif
DWORD nowMs(){
    static const LONGLONG hz=[](){LARGE_INTEGER f{};QueryPerformanceFrequency(&f);return f.QuadPart;}();
    LARGE_INTEGER t{};
    if(hz>0 && QueryPerformanceCounter(&t))return DWORD(t.QuadPart*1000/hz);
    return GetTickCount();
}
struct Device final : IDirect3DDevice9 {
    IDirect3DDevice9* real;
    Capture frame;
    HudCapture screen;
    ResolvePass resolve;
    Bindings state;
    Pending batch{state};
    Residency residency;
    FrameCosts costs;
#ifdef WORLD3D_METHOD_COUNTS
    U methodCounts[2][119]{};
    U countedEpoch=0,countedFrames=0;
    void publishMethods(){
        if(!frame.ptr||frame.epoch!=countedEpoch){
            countedEpoch=frame.ptr?frame.epoch:0;
            countedFrames=0;
        }else if(++countedFrames<8)return;
        if(countedFrames){
            static_assert(3072+sizeof(methodCounts)+12<=4096);
            auto* p=reinterpret_cast<U*>(frame.pipe.data+3072);
            store(p,0);
            store(p+1,countedEpoch);
            std::memcpy(p+2,methodCounts,sizeof(methodCounts));
            store(p+240,frame.number);
            store(p,frame.number);
        }
        countedFrames=0;
        std::memset(methodCounts,0,sizeof(methodCounts));
    }
#endif
    void flush(){
        uint64_t t=costs.begin();
        batch.flush(real);
        costs.add(costs.batchUs,t);
    }
    UINT width=0,height=0;
    bool cleared=false,auxiliary=false,mapTarget=false;
    DWORD sceneStart=0,uiStart=0,uiStyle=0,uiMask=0;
    void ui(D3DPRIMITIVETYPE kind,UINT step,bool indexed){
        ++frame.uiCalls;
        if(!frame.ptr) return;
        if(!uiStart) uiStart=nowMs();
        U fmt=state.fvf|(step<<16)|(U(kind)<<24)|(indexed?0x80000000u:0);
        if(!uiStyle)uiStyle=fmt;
        if(uiStyle!=fmt)uiMask=fmt;
    }
    void size(D3DPRESENT_PARAMETERS* opts){
        width=opts?opts->BackBufferWidth:0;
        height=opts?opts->BackBufferHeight:0;
        if(!width||!height){
            D3DVIEWPORT9 vp{};
            if(SUCCEEDED(real->GetViewport(&vp))){width=vp.Width;height=vp.Height;}
        }
    }
    explicit Device(IDirect3DDevice9* d,D3DPRESENT_PARAMETERS* p):real(d){size(p);frame.begin(nowMs(),width,height);screen.begin(frame);}
    #include "IDirect3DDevice9.inc"
    bool batching()const{return batch.enabled();}
    HRESULT drawGetFVF(DWORD* out){
        if(out&&batch.layout){*out=batch.layout;return D3D_OK;}
        batch.applyLayout(real);
        return real->GetFVF(out);
    }
    HRESULT drawGetTexture(DWORD stage,IDirect3DBaseTexture9** out){
        auto* current=batch.drawImage(stage);
        if(out&&current){
            *out=*current;
            if(*out)(*out)->AddRef();
            return D3D_OK;
        }
        return real->GetTexture(stage,out);
    }
    HRESULT drawGetTransform(D3DTRANSFORMSTATETYPE t,D3DMATRIX* out){
        if(out){
            if(t==D3DTS_WORLD&&batch.transformDirty){*out=state.world;return D3D_OK;}
            const unsigned i=Pending::matrixSlot(t);
            if(i<Pending::matrixCount&&(batch.matrixMask&(1u<<i))){
                *out=batch.matrix(i);return D3D_OK;
            }
        }
        return real->GetTransform(t,out);
    }
    HRESULT drawGetMaterial(D3DMATERIAL9* out){
        if(out&&batch.materialDirty){*out=batch.material;return D3D_OK;}
        return real->GetMaterial(out);
    }
    HRESULT drawGetRenderState(D3DRENDERSTATETYPE t,DWORD* out){
        if(batch.rs.read(U(t),out))return D3D_OK;
        batch.rs.applyOne(U(t),[&](unsigned,DWORD v){real->SetRenderState(t,v);++batch.applied;});
        return real->GetRenderState(t,out);
    }
    HRESULT drawGetTextureStageState(DWORD s,D3DTEXTURESTAGESTATETYPE t,DWORD* out){
        if(s<8&&U(t)<34&&batch.stage.read(s*34+U(t),out))return D3D_OK;
        if(s<8&&U(t)<34)batch.stage.applyOne(s*34+U(t),[&](unsigned,DWORD v){
            real->SetTextureStageState(s,t,v);++batch.applied;
        });
        return real->GetTextureStageState(s,t,out);
    }
    HRESULT drawGetSamplerState(DWORD s,D3DSAMPLERSTATETYPE t,DWORD* out){
        if(s<16&&U(t)<15&&batch.sampler.read(s*15+U(t),out))return D3D_OK;
        if(s<16&&U(t)<15)batch.sampler.applyOne(s*15+U(t),[&](unsigned,DWORD v){
            real->SetSamplerState(s,t,v);++batch.applied;
        });
        return real->GetSamplerState(s,t,out);
    }
    HRESULT drawSetRenderState(D3DRENDERSTATETYPE t,DWORD v){
        if(U(t)<256&&!batch.recording){
            if(batching())return batch.save(batch.rs,U(t),v);
            state.renderState(t,v);
        }
        return real->SetRenderState(t,v);
    }
    HRESULT drawSetTextureStageState(DWORD s,D3DTEXTURESTAGESTATETYPE t,DWORD v){
        if(s<8&&U(t)<34&&!batch.recording){
            if(!s)state.textureStage(t,v);
            if(s==1&&t==D3DTSS_COLOROP)state.secondOp=v;
            if(batching())return batch.save(batch.stage,s*34+U(t),v);
        }
        return real->SetTextureStageState(s,t,v);
    }
    HRESULT drawSetSamplerState(DWORD s,D3DSAMPLERSTATETYPE t,DWORD v){
        if(s<16&&U(t)<15&&!batch.recording){
            if(!s)state.sampling(t,v);
            if(batching())return batch.save(batch.sampler,s*15+U(t),v);
        }
        return real->SetSamplerState(s,t,v);
    }
    HRESULT drawSetTransform(D3DTRANSFORMSTATETYPE t,const D3DMATRIX* m){
        if(m&&batching()){
            if(t==D3DTS_WORLD)return batch.saveWorld(*m);
            if(batch.saveTransform(t,*m,screen.cameraDirty))return D3D_OK;
        }
        if(m&&!batch.recording){
            if(t==D3DTS_WORLD)state.world=*m;
            if(t==D3DTS_VIEW){state.view=*m;screen.cameraDirty=true;}
            if(t==D3DTS_PROJECTION){state.projection=*m;screen.cameraDirty=true;}
        }
        return real->SetTransform(t,m);
    }
    HRESULT drawEndStateBlock(IDirect3DStateBlock9** out){
        const unsigned mask=batch.recordedLights;
        HRESULT hr=real->EndStateBlock(out);
        if(SUCCEEDED(hr)){
            batch.record(false);
            if(mask&&out&&*out)LightBlock::attach(out,this,real,batch);
        }
        return hr;
    }
    HRESULT drawBeginStateBlock(){
        resolve.reject(13);
        batch.flush(real);
        HRESULT hr=real->BeginStateBlock();
        if(SUCCEEDED(hr))batch.record(true);
        return hr;
    }
    HRESULT drawSetLight(DWORD i,const D3DLIGHT9* light){
        if(batching()&&batch.saveLight(i,light))return D3D_OK;
        batch.recordLight(i);
        batch.applyLight(real,i);
        return real->SetLight(i,light);
    }
    HRESULT drawLightEnable(DWORD i,BOOL on){
        // Enabling an unknown light creates a default one. Keep that
        // transition and the driver's active-light limit in call order.
        return batch.enableLight(real,i,on);
    }
    HRESULT drawSetMaterial(const D3DMATERIAL9* value){
        if(value&&batching())return batch.saveMaterial(*value);
        return real->SetMaterial(value);
    }
    HRESULT drawCreateVertexBuffer(UINT n,DWORD usage,DWORD fvf,D3DPOOL pool,IDirect3DVertexBuffer9** result,HANDLE* shared){
        HRESULT hr=real->CreateVertexBuffer(n,usage,fvf,pool,result,shared);
        if(SUCCEEDED(hr)&&!shared)VertexBuffer::attach(result,n,0);
        return hr;
    }
    HRESULT drawCreateIndexBuffer(UINT n,DWORD usage,D3DFORMAT fmt,D3DPOOL pool,IDirect3DIndexBuffer9** result,HANDLE* shared){
        HRESULT hr=real->CreateIndexBuffer(n,usage,fmt,pool,result,shared);
        if(SUCCEEDED(hr)&&!shared&&(fmt==D3DFMT_INDEX16||fmt==D3DFMT_INDEX32))
            IndexBuffer::attach(result,n,fmt==D3DFMT_INDEX16?2:4);
        return hr;
    }
    HRESULT drawGetStreamSource(UINT slot,IDirect3DVertexBuffer9** buffer,UINT* off,UINT* step){
        HRESULT hr=real->GetStreamSource(slot,buffer,off,step);
        if(SUCCEEDED(hr))VertexBuffer::restore(buffer);
        return hr;
    }
    HRESULT drawGetIndices(IDirect3DIndexBuffer9** buffer){
        HRESULT hr=real->GetIndices(buffer);
        if(SUCCEEDED(hr))IndexBuffer::restore(buffer);
        return hr;
    }
    HRESULT drawProcessVertices(UINT src,UINT dest,UINT n,IDirect3DVertexBuffer9* vb,IDirect3DVertexDeclaration9* decl,DWORD flags){
        auto* b=VertexBuffer::find(vb);
        if(b)b->data.window.invalidate();
        return real->ProcessVertices(src,dest,n,b?b->real:vb,decl,flags);
    }
    HRESULT drawSetStreamSource(UINT slot,IDirect3DVertexBuffer9* vb,UINT off,UINT step){
        auto* b=VertexBuffer::find(vb);
        if(b)vb=b->real;
        HRESULT result=slot==0&&batching()?batch.saveStream(vb,off,step):real->SetStreamSource(slot,vb,off,step);
        if(SUCCEEDED(result)&&slot==0&&!batch.recording){
            state.stream=vb;state.vertices=b?&b->data:nullptr;state.stride=step;state.streamOffset=off;
        }
        return result;
    }
    HRESULT drawSetIndices(IDirect3DIndexBuffer9* ib){
        auto* b=IndexBuffer::find(ib);
        if(b)ib=b->real;
        HRESULT result=batching()?batch.saveIndices(ib):real->SetIndices(ib);
        if(SUCCEEDED(result)&&!batch.recording){state.indices=ib;state.triangles=b?&b->data:nullptr;}
        return result;
    }
    HRESULT drawSetTexture(DWORD stage,IDirect3DBaseTexture9* tx){
        HRESULT result=stage<2&&batching()?batch.saveImage(stage,tx):real->SetTexture(stage,tx);
        if(SUCCEEDED(result)&&!batch.recording){
            if(!stage)state.texture=tx;
            resolve.bound(stage,tx);
        }
        return result;
    }
    HRESULT drawSetFVF(DWORD format){
        if(!batch.recording)state.fvf=format;
        if(format&&batching())return batch.saveLayout(format);
        batch.applyLayout(real);
        return real->SetFVF(format);
    }
    HRESULT drawSetVertexDeclaration(IDirect3DVertexDeclaration9* decl){
        if(!batch.recording)state.fvf=0;
        batch.applyLayout(real);
        return real->SetVertexDeclaration(decl);
    }
    HRESULT drawReset(D3DPRESENT_PARAMETERS* opts){
        const unsigned externalLights=batch.externalLights;
        screen.reset();resolve={};auxiliary=mapTarget=false;frame.invalidate();residency={};batch.~Pending();new (&batch) Pending{state};state=Bindings{};
        batch.externalLights=externalLights;
        HRESULT result=real->Reset(opts);
        if(SUCCEEDED(result)){size(opts);frame.begin(nowMs(),width,height);screen.begin(frame);}
        return result;
    }
    HRESULT drawSetRenderTarget(DWORD index,IDirect3DSurface9* target){
        screen.viewportKnown=false;
        HRESULT hr=real->SetRenderTarget(index,target);
        if(SUCCEEDED(hr)&&index==0){
            auxiliary=HudCapture::offscreen(real,target,width,height);
            mapTarget=auxiliary&&MapTile::target(target);
            if(auxiliary)screen.write(target);
            resolve.target(target,auxiliary,width,height);
        }
        return hr;
    }
    HRESULT drawStretchRect(IDirect3DSurface9* source,const RECT* r,IDirect3DSurface9* dest,const RECT* q,D3DTEXTUREFILTERTYPE filter){
        resolve.reject(11);
        screen.write(dest);
        return real->StretchRect(source,r,dest,q,filter);
    }
    HRESULT drawUpdateSurface(IDirect3DSurface9* source,const RECT* r,IDirect3DSurface9* dest,const POINT* p){
        resolve.reject(11);
        screen.write(dest);
        return real->UpdateSurface(source,r,dest,p);
    }
    HRESULT drawColorFill(IDirect3DSurface9* target,const RECT* r,D3DCOLOR color){
        resolve.reject(11);
        screen.write(target);
        return real->ColorFill(target,r,color);
    }
    HRESULT drawClear(DWORD count,const D3DRECT* rect,DWORD flags,D3DCOLOR color,float z,DWORD stencil){
        if(auxiliary){
            ++costs.auxClears;
            auto hr=real->Clear(count,rect,flags,color,z,stencil);
            if(SUCCEEDED(hr))resolve.cleared(count,flags,color);
            else resolve.reject(5);
            return hr;
        }
        // Preserve the background colour before stripping the guest's clear
        // for its independent HUD surface. Scissored clears are local only.
        if(frame.ptr&&!count&&!frame.f.count&&(flags&D3DCLEAR_TARGET))
            frame.f.horizon=color&0xffffff;
        if(frame.accepted&&((!frame.hud&&!screen.wanted)||screen.direct))return D3D_OK;
        batch.flush(real);
        if(frame.accepted&&(flags&D3DCLEAR_TARGET)){color=0xff000000;cleared=!count;}
        return real->Clear(count,rect,flags,color,z,stencil);
    }
    bool posted(Draw d){
        resolve.sample(state.texture,false);
        if(auxiliary){
            ++costs.auxCalls;
            if(resolve.mesh(d.kind,d.indexed,state.fvf,state.worldSpace())){
                batch.compose(frame.accepted);
                return true;
            }
            flush();return false;
        }
        if(!sceneStart&&frame.ptr&&state.worldSpace())sceneStart=nowMs();
        if(frame.accepted&&(frame.hud||screen.wanted)&&!screen.direct&&!cleared){
            real->Clear(0,nullptr,D3DCLEAR_TARGET,0xff000000,1.f,0);
            cleared=true;
        }
        bool world=state.worldSpace();
        uint64_t t=costs.begin();
        bool consumed=frame.submit(state,d,real,batch.drawImage(1));
        costs.add(costs.worldUs,t);
        if(consumed){batch.compose(frame.accepted);return true;}
        flush();
        if(!world&&frame.ptr){
            if(!uiStart)uiStart=nowMs();
            costs.ui(real,state,d.kind,state.stride,d.tri,d.indexed,true);
        }
        return false;
    }
    HRESULT drawDrawIndexedPrimitive(D3DPRIMITIVETYPE kind,INT base,UINT first,UINT vertices,UINT offset,UINT tri){
        if(posted({kind,base,first,vertices,offset,tri,true}))return D3D_OK;
        uint64_t t=costs.begin();
        HRESULT result=real->DrawIndexedPrimitive(kind,base,first,vertices,offset,tri);
        costs.add(costs.otherUs,t);
        return result;
    }
    HRESULT drawDrawPrimitive(D3DPRIMITIVETYPE kind,UINT start,UINT tri){
        if(posted({kind,int(start),0,tri*3,0,tri,false}))return D3D_OK;
        uint64_t t=costs.begin();
        HRESULT result=real->DrawPrimitive(kind,start,tri);
        costs.add(costs.otherUs,t);
        return result;
    }
    HRESULT drawDrawPrimitiveUP(D3DPRIMITIVETYPE k,UINT n,const void* ptr,UINT stride){
        resolve.sample(state.texture,screen.direct&&frame.f.count&&ResolvePass::resolve(state.fvf,stride,k,n));
        if(auxiliary)resolve.reject(12);
        // A zone handover can draw a map or loading UI before the first
        // world call while the previous frame is still acknowledged.
        if(auxiliary||(frame.accepted&&!frame.f.count)){
            state.stream=nullptr;state.vertices=nullptr;flush();++costs.auxCalls;
            uint64_t t=costs.begin();
            MapTile tile(real,mapTarget&&!batch.recording,k,n,stride);
            HRESULT hr=real->DrawPrimitiveUP(k,n,ptr,stride);
            costs.add(costs.auxTime,t);return hr;
        }
        auto image=batch.drawImage();
        ui(k,stride,false);
        costs.panel(batch.writes,batch.applied);
        costs.ui(real,state,k,stride,n,false,false,image);
        uint64_t start=costs.begin();
        screen.add(frame,state,real,k,n,ptr,stride,image,batch.drawImage(1));
        costs.add(costs.hudStage,start);
        if(screen.direct||(!frame.hud&&!screen.wanted)){
            if(screen.direct&&!batch.recording)batch.compose(frame.accepted);
            if(state.stream)batch.saveStream(nullptr,0,0);
            state.stream=nullptr;state.vertices=nullptr;
            return D3D_OK;
        }
        state.stream=nullptr;
        flush();
        uint64_t t=costs.begin();
        HRESULT result=real->DrawPrimitiveUP(k,n,ptr,stride);
        costs.add(costs.screenUs,t);
        return result;
    }
    HRESULT drawDrawIndexedPrimitiveUP(D3DPRIMITIVETYPE k,UINT first,UINT vertices,UINT tri,const void* ii,
                                       D3DFORMAT fmt,const void* vv,UINT step){
        resolve.reject(12);
        if(auxiliary||(frame.accepted&&!frame.f.count)){
            state.indices=nullptr;state.stream=nullptr;state.vertices=nullptr;state.triangles=nullptr;
            flush();
            return real->DrawIndexedPrimitiveUP(k,first,vertices,tri,ii,fmt,vv,step);
        }
        batch.applyImage(real);
        ui(k,step,true);
        costs.ui(real,state,k,step,tri,true,false);
        if(screen.wanted)screen.reject(0x80000000u|U(k));
        if(screen.direct||(!frame.hud&&!screen.wanted)){
            if(state.stream)batch.saveStream(nullptr,0,0);
            if(state.indices)batch.saveIndices(nullptr);
            state.stream=nullptr;state.vertices=nullptr;state.indices=nullptr;state.triangles=nullptr;
            return D3D_OK;
        }
        state.stream=nullptr;state.indices=nullptr;
        flush();
        uint64_t t=costs.begin();
        HRESULT result=real->DrawIndexedPrimitiveUP(k,first,vertices,tri,ii,fmt,vv,step);
        costs.add(costs.screenUs,t);
        return result;
    }
    HRESULT drawPresent(const RECT* s,const RECT* d,HWND wnd,const RGNDATA* dirty){
        batch.flush(real);
        if(!resolve.finish(screen.direct&&!screen.unknown&&frame.f.count&&!frame.f.dropped&&!frame.f.missing)){
            if(frame.ptr){
                auto* ctrl=frame.pipe.c;
                store(&ctrl->resolveCause,resolve.now.failure);
                store(&ctrl->resolveMisses,load(&ctrl->resolveMisses)+1);
            }
            frame.pipe.release();
            frame.ptr=nullptr;
        }
        screen.publish(frame);
        bool show=!frame.accepted||(!screen.direct&&(frame.hud||screen.wanted))||!frame.f.count;
        DWORD before=nowMs();
        auto hr=show?real->Present(s,d,wnd,dirty):D3D_OK;
        const bool evict=frame.ptr&&residency.ready(frame.epoch,!show&&screen.direct&&!batch.recording&&
            !frame.f.missing&&!frame.f.dropped,load(&frame.pipe.c->pressure),before,
            show&&!frame.accepted&&frame.f.count&&SUCCEEDED(hr));
        if(evict){
            if(SUCCEEDED(real->EvictManagedResources())){
                auto* counter=&frame.pipe.c->guestEvictions;
                store(counter,load(counter)+1);
            }
        }
        DWORD t=(show||evict)?nowMs():before;
        if(frame.ptr){
            auto& ctrl=*frame.pipe.c;
            store(&ctrl.resolvePasses,resolve.now.commands);
            store(&ctrl.resolveSaved,resolve.now.saved);
            store(&ctrl.resolveRejected,resolve.cooling()?4:resolve.now.failure);
            store(&ctrl.resolveResumed,resolve.resumed);
            DWORD start=sceneStart?sceneStart:before;
            DWORD uiFirst=uiStart&&uiStart-frame.f.time>=start-frame.f.time?uiStart:before;
            store(&ctrl.gameBeforeDraw,start-frame.f.time);store(&ctrl.worldCommands,uiFirst-start);
            store(&ctrl.uiCommands,before-uiFirst);store(&ctrl.guestSwap,t-before);
            // Numeric frame history between the control and optional HUD probes.
            // Publish the frame number last. A reader rejects incomplete windows.
            static_assert(sizeof(Control)<=2176 && 2176+13*12<=2336);
            auto* timing=reinterpret_cast<U*>(frame.pipe.data+2176)+3*(frame.number%13);
            auto pack=[](DWORD a,DWORD b)->U{
                return (a>65535?65535:a)|((b>65535?65535:b)<<16);
            };
            store(timing,0);
            store(timing+1,pack(start-frame.f.time,uiFirst-start));
            store(timing+2,pack(before-uiFirst,t-before));
            store(timing,frame.number);
            costs.publish(ctrl,frame.number,show,(t-frame.f.time)*1000,batch.groups,
                          start-frame.f.time,uiFirst-start,before-uiFirst,
                          screen.draws,screen.images.count,screen.micros);
            store(&ctrl.lightFrame,0);
            store(&ctrl.lightDelayed,batch.delayedDisables);
            store(&ctrl.lightMerged,batch.mergedLights);
            store(&ctrl.lightFrame,frame.number);
            store(&ctrl.scalarSets,batch.writes);store(&ctrl.scalarCalls,batch.applied);
            store(&ctrl.userShape,uiStyle);store(&ctrl.uiFormat,uiMask);store(&ctrl.swapped,show);
        }
#ifdef WORLD3D_METHOD_COUNTS
        publishMethods();
#endif
        frame.end(show&&SUCCEEDED(hr),t,sceneStart);
        sceneStart=uiStart=uiStyle=uiMask=0;batch.writes=batch.applied=batch.groups=0;
        frame.begin(t,width,height);cleared=false;screen.begin(frame);
        resolve.start(frame.epoch,frame.number,frame.ptr?frame.pipe.c->seed:0,screen.direct);
        if(frame.ptr)costs.start(frame.number);else costs.enabled=false;
        return hr;
    }
};
struct Factory final: IDirect3D9 {
    IDirect3D9* real;
    explicit Factory(IDirect3D9* d):real(d){}
    #include "IDirect3D9.inc"
    HRESULT drawCreateDevice(UINT i,D3DDEVTYPE type,HWND wnd,DWORD flags,D3DPRESENT_PARAMETERS* pp,IDirect3DDevice9** dest){
        auto result=real->CreateDevice(i,type,wnd,flags,pp,dest);
        if(SUCCEEDED(result)&&dest&&*dest){
            auto obj=new(std::nothrow) Device(*dest,pp);
#ifdef WORLD3D_HIT_TEST
            if(obj)watchMouse(wnd?wnd:(pp?pp->hDeviceWindow:nullptr));
#endif
            if(obj)*dest=obj;
        }
        return result;
    }
};
}
extern "C" IDirect3D9* WINAPI Direct3DCreate9(UINT sdk){
    static const auto create=graphicsExport("Direct3DCreate9",&Direct3DCreate9);
    if(!create)return nullptr;
    auto d=create(sdk);
    if(!d)return nullptr;
    auto obj=new(std::nothrow) Factory(d);
    return obj?obj:d;
}
