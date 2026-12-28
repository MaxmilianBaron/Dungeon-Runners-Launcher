// The same lifetime and range invariants apply to the mobile D3D9 adapter.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d9.h>
#include <cstdio>
#include "../device/HudCapture.hpp"
#include "../device/MapTile.hpp"
#include <memory>
#include <vector>
#include "../device/StateBatch.hpp"
#include "../device/LightBlock.hpp"
#define CHECK(e) do{if(!(e)){std::fprintf(stderr,"Buffer check failed at %d: %s\n",__LINE__,#e);return 1;}}while(0)
using namespace world3d;
int main(){
    BufferWindow w{128};
    w.insert(40,14,true);
    CHECK(w.contains(40,14)&&!w.contains(39,1)&&!w.contains(53,2));
    w.insert(54,50,false);
    CHECK(w.contains(40,64));
    w.insert(0,12,false);
    CHECK(!w.contains(14,32)&&!w.contains(0,40));
    w.insert(0xfffffff0,80,false);
    CHECK(w.last==0&&!w.valid(127,0xffffffff));
    auto win=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,32,32,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    auto* api=Direct3DCreate9(D3D_SDK_VERSION);
    CHECK(api&&win);
    D3DPRESENT_PARAMETERS pp{};
    pp.BackBufferWidth=pp.BackBufferHeight=32;
    pp.Windowed=TRUE;pp.SwapEffect=D3DSWAPEFFECT_DISCARD;pp.hDeviceWindow=win;
    IDirect3DDevice9* dev=nullptr;
    CHECK(SUCCEEDED(api->CreateDevice(0,D3DDEVTYPE_HAL,win,D3DCREATE_HARDWARE_VERTEXPROCESSING,&pp,&dev)));
    {
        IDirect3DSurface9* original=nullptr;
        CHECK(SUCCEEDED(dev->GetRenderTarget(0,&original)));
        CHECK(!HudCapture::offscreen(dev,original,32,32));
        IDirect3DTexture9* tx=nullptr;
        CHECK(SUCCEEDED(dev->CreateTexture(32,32,1,D3DUSAGE_RENDERTARGET,D3DFMT_A8R8G8B8,D3DPOOL_DEFAULT,&tx,nullptr)));
        IDirect3DSurface9* target=nullptr;
        CHECK(SUCCEEDED(tx->GetSurfaceLevel(0,&target)));
        CHECK(SUCCEEDED(dev->SetRenderTarget(0,target)));
        CHECK(HudCapture::offscreen(dev,target,32,32)&&HudCapture::offscreen(dev,target,64,48));
        CHECK(SUCCEEDED(dev->Clear(0,nullptr,D3DCLEAR_TARGET,0xff38ae90u,1,0)));
        CHECK(SUCCEEDED(dev->SetRenderTarget(0,original)));
        CHECK(!HudCapture::offscreen(dev,original,32,32));
        D3DSURFACE_DESC desc{};
        CHECK(SUCCEEDED(tx->GetLevelDesc(0,&desc)));
        HudCapture hud;
        auto& copy=hud.large;
        auto map=[&](U zone,U time){
            D3DLOCKED_RECT pixels{};
            if(FAILED(copy.read(dev,tx,desc,&pixels,zone,time,hud.serial)))return 0u;
            U pixel=0;std::memcpy(&pixel,pixels.pBits,4);
            copy.copy->UnlockRect();
            return pixel;
        };
        CHECK(map(1,100)==0xff38ae90u&&!copy.reused);
        CHECK(map(1,200)==0xff38ae90u&&copy.reused);
        CHECK(SUCCEEDED(dev->ColorFill(target,nullptr,0xff834928u)));
        hud.write(target);
        CHECK(map(1,220)==0xff834928u&&!copy.reused);
        CHECK(SUCCEEDED(dev->ColorFill(target,nullptr,0xff2199bau)));
        CHECK(map(2,240)==0xff2199bau&&!copy.reused);
        copy.stored[1]={900,copy.identity};
        hud.releaseStaging();
        CHECK(!copy.copy);
        copy.begin(2);
        CHECK(!copy.retained(tx,900,desc,2,245));
        copy.begin(1);
        CHECK(copy.retained(tx,900,desc,2,245));
        CHECK(!copy.retained(tx,904,desc,2,245));
        CHECK(!copy.retained(tx,900,desc,3,245));
        CHECK(!copy.retained(tx,900,desc,2,1240));
        CHECK(map(2,280)==0xff2199bau&&!copy.reused);
        CHECK(copy.retained(tx,900,desc,2,280));
        copy.begin(1);
        CHECK(!copy.retained(tx,900,desc,2,281));
        // Recreate the entire slot and check the actual payload, including
        // a changed layout, a GPU write, a missed frame and a zone change.
        std::vector<Byte> page(capacity);
        auto typed=std::make_unique<Capture>();
        auto& frame=*typed;
        Control ctrl{};
        frame.pipe.c=&ctrl;frame.ptr=page.data();frame.pipe.index=1;
        frame.requested=CompositeHud;frame.accepted=true;frame.epoch=5;
        auto& stage=hud.small;
        auto submit=[&](U reserved,U when,U expected,bool present){
            ++frame.number;frame.f={};frame.f.time=when;frame.f.length=payload;
            hud.begin(frame);
            if(reserved&&!reservePixels(frame.f,reserved))return false;
            U ref=hud.image(frame,tx,dev);
            if(!ref||hud.unknown||!(ref&dynamicId)||(stage.copy==nullptr)!=present)return false;
            Image image{};
            std::memcpy(&image,frame.ptr+(ref&~dynamicId),sizeof(image));
            U value=0;std::memcpy(&value,frame.ptr+image.start,4);
            hud.releaseStaging();
            return value==expected&&hud.reuse==U(present)&&hud.reads==U(!present);
        };
        CHECK(submit(0,301,0xff2199bau,false));
        CHECK(submit(0,320,0xff2199bau,true));
        CHECK(submit(32,330,0xff2199bau,false));
        CHECK(submit(32,340,0xff2199bau,true));
        CHECK(SUCCEEDED(dev->ColorFill(target,nullptr,0xff281b63u)));
        hud.write(target);
        CHECK(submit(32,350,0xff281b63u,false));
        hud.begin(frame);
        std::memset(page.data(),0,page.size());
        CHECK(submit(32,360,0xff281b63u,false));
        CHECK(submit(32,370,0xff281b63u,true));
        frame.epoch++;
        CHECK(submit(32,380,0xff281b63u,false));
        frame.pipe.index=slots;frame.pipe.c=nullptr;frame.ptr=nullptr;
        target->Release();original->Release();tx->Release();
    }
    {
        IDirect3DTexture9* tx=nullptr;
        CHECK(SUCCEEDED(dev->CreateTexture(512,512,1,D3DUSAGE_RENDERTARGET,D3DFMT_A8R8G8B8,D3DPOOL_DEFAULT,&tx,nullptr)));
        IDirect3DSurface9* surface=nullptr;
        CHECK(SUCCEEDED(tx->GetSurfaceLevel(0,&surface)));
        CHECK(MapTile::target(surface));
        surface->Release();tx->Release();
        CHECK(SUCCEEDED(dev->SetFVF(0x142)));
        CHECK(SUCCEEDED(dev->SetTextureStageState(0,D3DTSS_TEXCOORDINDEX,1)));
        CHECK(SUCCEEDED(dev->SetTextureStageState(1,D3DTSS_COLOROP,D3DTOP_SELECTARG1)));
        auto stages=[&](DWORD uv,DWORD op){
            DWORD u=0,v=0;
            return SUCCEEDED(dev->GetTextureStageState(0,D3DTSS_TEXCOORDINDEX,&u))&&u==uv&&
                   SUCCEEDED(dev->GetTextureStageState(1,D3DTSS_COLOROP,&v))&&v==op;
        };
        {
            MapTile tile(dev,true,D3DPT_TRIANGLEFAN,2,24);
            CHECK(stages(0,D3DTOP_DISABLE));
        }
        CHECK(stages(1,D3DTOP_SELECTARG1));
        {
            MapTile ordinary(dev,false,D3DPT_TRIANGLEFAN,2,24);
            MapTile strip(dev,true,D3DPT_TRIANGLESTRIP,2,24);
            CHECK(stages(1,D3DTOP_SELECTARG1));
            CHECK(SUCCEEDED(dev->SetFVF(0x242)));
            MapTile mask(dev,true,D3DPT_TRIANGLEFAN,2,24);
            CHECK(stages(1,D3DTOP_SELECTARG1));
            CHECK(SUCCEEDED(dev->SetFVF(0x142)));
            CHECK(SUCCEEDED(dev->SetTextureStageState(1,D3DTSS_COLOROP,D3DTOP_MODULATE)));
            MapTile other(dev,true,D3DPT_TRIANGLEFAN,2,24);
            CHECK(stages(1,D3DTOP_MODULATE));
        }
        CHECK(SUCCEEDED(dev->SetTextureStageState(0,D3DTSS_TEXCOORDINDEX,0)));
        CHECK(SUCCEEDED(dev->SetTextureStageState(1,D3DTSS_COLOROP,D3DTOP_DISABLE)));
    }
    {
        Pending::States<34> states;
        DWORD value=17;
        CHECK(!states.read(33,&value)&&value==17);
        states.set(33,82);
        CHECK(!states.read(34,&value)&&!states.read(33,nullptr));
        CHECK(states.read(33,&value)&&value==82);
        states.set(33,96);
        CHECK(states.read(33,&value)&&value==96);
        unsigned calls=0;
        states.apply([&](unsigned index,DWORD v){if(index==33&&v==96)++calls;});
        CHECK(calls==1&&!states.read(33,&value));
    }
    Bindings pendingState;
    {
        Bindings mirror{};
        Pending queued{mirror};
        DWORD expected[256]{}; std::copy_n(mirror.state,256,expected);
        bool valid[256]{};
        unsigned seed=93;
        for(unsigned pass=0;pass<256;++pass){
            for(unsigned j=0;j<320;++j){
                seed=seed*1664525u+1013904223u;
                unsigned k=seed>>24;
                queued.save(queued.rs,k,seed);
                expected[k]=seed;valid[k]=true;
                if(j%7==0){
                    unsigned reads=0;
                    queued.rs.applyOne(k,[&](unsigned i,DWORD v){
                        reads+=i==k&&v==expected[k];
                    });
                    CHECK(reads==1);
                    valid[k]=false;
                }
            }
            unsigned next=0;
            bool ordered=true;
            queued.rs.apply([&](unsigned i,DWORD v){
                while(next<256&&!valid[next])++next;
                if(i!=next||v!=expected[i])ordered=false;
                ++next;
                valid[i]=false;
            });
            CHECK(ordered);
            DWORD ignored=0;
            for(unsigned i=0;i<256;++i){
                CHECK(!valid[i]&&!queued.rs.read(i,&ignored));
                CHECK(mirror.state[i]==expected[i]);
            }
        }
    }
    Pending batch{pendingState};
    for(bool accepted:{false,true}){
        CHECK(!batch.enabled());
        batch.compose(accepted);
        CHECK(batch.enabled()==accepted);
        batch.flush(dev);
        CHECK(!batch.enabled());
        batch.record(true);
        batch.compose(accepted);
        CHECK(!batch.enabled());
        batch.record(false);
        CHECK(batch.enabled()==accepted);
        batch.flush(dev);
        CHECK(!batch.enabled());
    }
    for(unsigned j=0;j<20;j++){
        IDirect3DVertexBuffer9* stream=nullptr;
        CHECK(SUCCEEDED(dev->CreateVertexBuffer(128,D3DUSAGE_DYNAMIC|D3DUSAGE_WRITEONLY,0,D3DPOOL_DEFAULT,&stream,nullptr)));
        auto* raw=stream;
        VertexBuffer::attach(&stream,128,0);
        auto* mirror=VertexBuffer::find(stream);
        CHECK(mirror&&raw==mirror->real&&!VertexBuffer::find(raw));
        void* data=nullptr;
        CHECK(SUCCEEDED(stream->Lock(0,0,&data,D3DLOCK_DISCARD)));
        std::memset(data,12,128);CHECK(SUCCEEDED(stream->Unlock()));
        CHECK(mirror->data.at(127,1)&&*mirror->data.at(127,1)==12);
        CHECK(SUCCEEDED(stream->Lock(40,64,&data,D3DLOCK_DISCARD)));
        CHECK(!mirror->data.at(0,1));
        std::memset(data,13,64);CHECK(SUCCEEDED(stream->Unlock()));
        CHECK(!mirror->data.at(0,1)&&*mirror->data.at(51,4)==13);
        CHECK(SUCCEEDED(stream->Lock(44,8,&data,D3DLOCK_NOOVERWRITE)));
        std::memset(data,14,8);CHECK(SUCCEEDED(stream->Unlock()));
        CHECK(*mirror->data.at(44,8)==14&&*mirror->data.at(52,1)==13);
        CHECK(mirroredBytes==128);
        CHECK(SUCCEEDED(batch.saveStream(raw,4,36)));
        CHECK(SUCCEEDED(batch.saveStream(raw,0,32)));
        auto* original=stream;
        stream->Release();stream=nullptr;
        CHECK(batch.vertex.resource==raw);
        batch.flush(dev);
        CHECK(!batch.vertex.resource&&!batch.vertex.changed);
        UINT offset=0,stride=0;
        CHECK(SUCCEEDED(dev->GetStreamSource(0,&stream,&offset,&stride)));
        CHECK(stream==raw);
        VertexBuffer::restore(&stream);
        CHECK(stream==original&&stride==32);
        stream->Release();
        CHECK(SUCCEEDED(dev->SetStreamSource(0,nullptr,0,0)));
        CHECK(!mirroredBytes);
    }
    IDirect3DIndexBuffer9* ib=nullptr;
    CHECK(SUCCEEDED(dev->CreateIndexBuffer(12,0,D3DFMT_INDEX16,D3DPOOL_MANAGED,&ib,nullptr)));
    IndexBuffer::attach(&ib,12,2);
    void* values=nullptr;
    CHECK(SUCCEEDED(ib->Lock(0,12,&values,0)));std::memset(values,1,12);
    CHECK(SUCCEEDED(ib->Unlock()));
    CHECK(IndexBuffer::find(ib)->data.at(0,12)!=nullptr);
    CHECK(SUCCEEDED(ib->Lock(0,12,&values,D3DLOCK_READONLY)));
    CHECK(SUCCEEDED(ib->Unlock()));
    CHECK(IndexBuffer::find(ib)->data.window.revision==1);
    {
        IDirect3DVertexBuffer9* stream=nullptr;
        CHECK(SUCCEEDED(dev->CreateVertexBuffer(128,0,0x112,D3DPOOL_MANAGED,&stream,nullptr)));
        VertexBuffer::attach(&stream,128,0);
        auto* v=VertexBuffer::find(stream);
        CHECK(v);
        Bindings d;
        d.stream=stream;d.indices=ib;d.vertices=&v->data;d.triangles=&IndexBuffer::find(ib)->data;
        d.stride=32;d.fvf=0x112;
        auto g=std::make_unique<Geometry>();
        std::vector<Byte> page(payload+1024);
        Frame f{};f.number=1;f.length=payload;
        Byte data[96]{};
        uint16_t ids[]={0,1,2};
        auto submit=[&](){
            v->data.begin(0,sizeof(data),data,0);v->data.write();
            d.triangles->begin(0,sizeof(ids),ids,0);d.triangles->write();
            return g->copy(page.data(),f,d,{D3DPT_TRIANGLELIST,0,0,3,0,1,true});
        };
        CHECK(submit()==payload);
        const U end=f.length;
        page[end]=0xab;
        CHECK(submit()==payload&&f.length==end&&page[end]==0xab&&g->saved==end-payload);
        data[95]=9;
        CHECK(submit()==end&&page[end+95]==9);
        const U next=f.length;
        ids[2]=1;
        CHECK(submit()==next&&submit()==next);
#ifdef WORLD3D_NATIVE_WORLD
        uint16_t shifted[]={1,2,3};
        auto repeat=[&](bool indexed){
            return g->copy(page.data(),f,d,{D3DPT_TRIANGLELIST,-1,1,3,0,1,indexed});
        };
        d.triangles->begin(0,sizeof(shifted),shifted,0);d.triangles->write();
        U packed=f.length;
        CHECK(repeat(true)==packed&&g->pendingIndices==2);
        CHECK(repeat(true)==packed&&g->pendingIndices==0);
        d.fvf=0x142;d.stride=24;
        packed=f.length;
        CHECK(repeat(false)==packed&&g->pendingIndices==1);
        CHECK(repeat(false)==packed&&g->pendingIndices==0);
        data[0]=42;
        v->data.begin(0,sizeof(data),data,0);v->data.write();
        CHECK(repeat(false)==packed+80&&page[packed]==0&&page[packed+80]==42);
        d.fvf=0x112;d.stride=32;
        CHECK(repeat(false)!=0);
        packed=f.length;
        CHECK(repeat(false)==packed);
        IDirect3DIndexBuffer9* wide=nullptr;
        CHECK(SUCCEEDED(dev->CreateIndexBuffer(12,0,D3DFMT_INDEX32,D3DPOOL_MANAGED,&wide,nullptr)));
        IndexBuffer::attach(&wide,12,4);
        d.indices=wide;d.triangles=&IndexBuffer::find(wide)->data;
        U wideIds[]={1,2,3};
        d.triangles->begin(0,sizeof(wideIds),wideIds,0);d.triangles->write();
        packed=f.length;
        CHECK(repeat(true)==packed&&g->pendingIndices==3);
        CHECK(repeat(true)==packed&&g->pendingIndices==0);
        // Force the direct lock path on a second draw of the same range.
        CHECK(SUCCEEDED(wide->Lock(0,12,&values,0)));
        std::memcpy(values,wideIds,12);
        CHECK(SUCCEEDED(wide->Unlock()));
        d.triangles=nullptr;
        CHECK(repeat(true)==packed&&g->pendingIndices==0&&f.length==packed+108);
        wide->Release();
#endif
        stream->Release();
    }
    ib->Release();
    CHECK(!mirroredBytes);
    IDirect3DTexture9* texture=nullptr;
    CHECK(SUCCEEDED(dev->CreateTexture(16,16,1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&texture,nullptr)));
    CHECK(!batch.drawImage());
    batch.saveImage(0,texture);batch.saveImage(0,texture);
    texture->Release();
    CHECK(batch.drawImage()&&*batch.drawImage()==texture);
    IDirect3DBaseTexture9* before=nullptr;
    CHECK(SUCCEEDED(dev->GetTexture(0,&before))&&!before);
    batch.saveLayout(D3DFVF_XYZ|D3DFVF_TEX1);
    batch.saveLayout(D3DFVF_XYZ|D3DFVF_DIFFUSE);
    batch.flush(dev);
    IDirect3DBaseTexture9* actual=nullptr;
    CHECK(SUCCEEDED(dev->GetTexture(0,&actual))&&actual==texture);
    actual->Release();
    DWORD current=0;
    CHECK(SUCCEEDED(dev->GetFVF(&current))&&current==(D3DFVF_XYZ|D3DFVF_DIFFUSE));
    CHECK(!batch.drawImage());
    batch.saveImage(0,nullptr);
    CHECK(batch.drawImage()&&!*batch.drawImage());
    batch.flush(dev);
    CHECK(SUCCEEDED(dev->GetTexture(0,&actual))&&!actual);
    CHECK(batch.applied==23&&batch.writes==45);
    for(unsigned k=0;k<256;k++){
        batch.save(batch.rs,D3DRS_SRCBLEND,k&1?D3DBLEND_ONE:D3DBLEND_ZERO);
        CHECK(pendingState.state[D3DRS_SRCBLEND]==(k&1?D3DBLEND_ONE:D3DBLEND_ZERO));
        CHECK(batch.rs.read(D3DRS_SRCBLEND,&current)&&current==pendingState.state[D3DRS_SRCBLEND]);
        CHECK(pendingState.packet.mode==~0u);
        pendingState.packet.mode=0;
        batch.save(batch.sampler,3*15+D3DSAMP_ADDRESSU,D3DTADDRESS_CLAMP);
        batch.save(batch.stage,5*34+D3DTSS_COLOROP,D3DTOP_ADD);
    }
    batch.flush(dev);
    CHECK(!batch.rs.read(D3DRS_SRCBLEND,&current));
    CHECK(batch.applied==26&&batch.writes==45+768);
    CHECK(SUCCEEDED(dev->GetRenderState(D3DRS_SRCBLEND,&current))&&current==D3DBLEND_ONE);
    CHECK(SUCCEEDED(dev->GetSamplerState(3,D3DSAMP_ADDRESSU,&current))&&current==D3DTADDRESS_CLAMP);
    CHECK(SUCCEEDED(dev->GetTextureStageState(5,D3DTSS_COLOROP,&current))&&current==D3DTOP_ADD);
    batch.flush(dev);
    CHECK(batch.applied==26);
    // Retain two independent bindings even when the game drops its
    // references. An explicit unbind must not use a previous terrain layer.
    CHECK(SUCCEEDED(dev->CreateTexture(32,32,1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&texture,nullptr)));
    CHECK(FAILED(batch.saveImage(2,texture))&&!batch.drawImage(2));
    CHECK(SUCCEEDED(batch.saveImage(1,texture)));
    CHECK(!batch.drawImage()&&batch.drawImage(1)&&*batch.drawImage(1)==texture);
    batch.saveImage(0,texture);
    batch.saveImage(1,nullptr);
    CHECK(batch.drawImage(1)&&!*batch.drawImage(1)&&*batch.drawImage()==texture);
    batch.saveImage(1,texture);
    texture->Release();
    batch.flush(dev);
    CHECK(!batch.drawImage()&&!batch.drawImage(1));
    CHECK(SUCCEEDED(dev->GetTexture(1,&actual))&&actual==texture);
    actual->Release();
    batch.saveImage(0,nullptr);batch.saveImage(1,nullptr);
    batch.flush(dev);
    CHECK(SUCCEEDED(dev->GetTexture(0,&actual))&&!actual);
    CHECK(SUCCEEDED(dev->GetTexture(1,&actual))&&!actual);
    CHECK(batch.applied==30&&batch.writes==45+768+6);
    {
        auto frame=std::make_unique<Capture>();
        std::vector<Byte> page(capacity);
        frame->ptr=page.data();frame->epoch=7;frame->number=2;
        frame->f.viewWidth=frame->f.viewHeight=32;
        frame->f.length=payload;
        Bindings state;
        state.fvf=0x242;
        state.secondOp=D3DTOP_MODULATE;
        HudCapture hud;
        hud.wanted=true;hud.stamp=frame->number;
        Byte square[4*32]{};
        CHECK(SUCCEEDED(dev->CreateTexture(16,16,1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&texture,nullptr)));
        batch.saveImage(1,texture);
        texture->Release();
        auto panel=[&](){
            hud.add(*frame,state,dev,D3DPT_TRIANGLESTRIP,2,square,32,batch.drawImage(),batch.drawImage(1));
            const Panel* p=reinterpret_cast<const Panel*>(page.data()+panelAt(frame->f.uiCount?frame->f.uiCount-1:0));
            return p->mask;
        };
        U mask=panel();
        CHECK(!hud.unknown&&frame->f.uiCount==1&&(mask&dynamicId));
        batch.flush(dev);
        CHECK(panel()==mask&&!hud.unknown);
        batch.saveImage(1,nullptr);
        CHECK(!panel()&&!hud.unknown);
        batch.flush(dev);
        CHECK(!panel()&&frame->f.uiCount==4);
        frame->requested=NativePanelTransform;
        auto cameraOffset=[&](){
            panel();
            return reinterpret_cast<const Panel*>(page.data()+panelAt(frame->f.uiCount-1))->primitive>>4;
        };
        const auto first=cameraOffset();
        CHECK(first&&!hud.cameraDirty&&cameraOffset()==first);
        state.world._41=4;
        CHECK(cameraOffset()==first);
        state.view._41=10;
        hud.cameraDirty=true;
        const auto other=cameraOffset();
        CHECK(other>first&&cameraOffset()==other);
        D3DVIEWPORT9 mini{8,8,16,16,0,1};
        CHECK(SUCCEEDED(dev->SetViewport(&mini)));
        hud.viewportKnown=false;
        const auto clipped=cameraOffset();
        CHECK(clipped>other&&cameraOffset()==clipped&&!hud.unknown);
        D3DVIEWPORT9 full{0,0,32,32,0,1};
        CHECK(SUCCEEDED(dev->SetViewport(&full)));
        frame->ptr=nullptr;
    }
    {
        Bindings sceneState;
        Pending scene{sceneState};
        bool cameraDirty=false;
        D3DMATRIX m{};
        m._11=m._22=m._33=m._44=1;
        CHECK(!scene.saveTransform(D3DTS_WORLD,m,cameraDirty)&&!scene.saveTransform(D3DTRANSFORMSTATETYPE(1000),m,cameraDirty));
        auto checkFloat=[](DWORD bits){
            float value;
            std::memcpy(&value,&bits,sizeof bits);
            D3DLIGHT9 input{};
            input.Attenuation0=value;
            input.Attenuation1=1.f;
            const bool valid=value>=0.f;
            if(Pending::validLightTerms(input)!=valid)return false;
            input.Attenuation0=-0.f;
            input.Attenuation1=value;
            if(Pending::validLightTerms(input)!=valid)return false;
            input.Attenuation0=1.f;
            input.Attenuation1=0.f;
            input.Attenuation2=value;
            return Pending::validLightTerms(input)==valid;
        };
        for(DWORD bits:{0u,1u,0x7f7fffffu,0x7f800000u,0x7f800001u,0x7fc00000u}){
            CHECK(checkFloat(bits)&&checkFloat(bits|0x80000000u));
        }
        DWORD seed=41;
        for(unsigned j=0;j<1000000;++j){
            seed=1664525u*seed+1013904223u;
            CHECK(checkFloat(seed));
        }
        D3DLIGHT9 light{};
        CHECK(!scene.saveLight(0,&light)&&!scene.saveLight(0,nullptr));
        light.Type=D3DLIGHT_POINT;light.Range=200;light.Attenuation1=-1;
        CHECK(!scene.saveLight(0,&light));
        light.Attenuation1=1;
        CHECK(!scene.saveLight(Pending::lightCount,&light));
        for(unsigned j=0;j<128;j++){
            for(unsigned k=0;k<Pending::matrixCount;k++){
                const auto t=Pending::transformKey(k);
                CHECK(Pending::matrixSlot(t)==k);
                m._41=float(128*k+j);
                CHECK(scene.saveTransform(t,m,cameraDirty));
            }
            for(unsigned k=0;k<Pending::lightCount;k++){
                light.Position.x=float(128*k+j);
                CHECK(scene.saveLight(k,&light));
            }
        }
        scene.applyLight(dev,3);
        CHECK(scene.applied==1);
        CHECK(SUCCEEDED(dev->LightEnable(3,TRUE)));
        CHECK(SUCCEEDED(dev->GetLight(3,&light))&&light.Position.x==511.f);
        scene.flush(dev);
        CHECK(scene.applied==26&&scene.writes==3328);
        for(unsigned i=0;i<Pending::matrixCount;i++){
            CHECK(SUCCEEDED(dev->GetTransform(Pending::transformKey(i),&m)));
            CHECK(m._41==float(128*i+127));
        }
        for(unsigned i=0;i<Pending::lightCount;i++){
            CHECK(SUCCEEDED(dev->GetLight(i,&light))&&light.Position.x==float(128*i+127));
        }
        BOOL enabled=FALSE;
        CHECK(SUCCEEDED(dev->GetLightEnable(3,&enabled))&&enabled);
        CHECK(SUCCEEDED(dev->LightEnable(3,FALSE)));
        scene.flush(dev);
        CHECK(!scene.lightMask&&!scene.matrixMask&&scene.applied==26);
        {
            Pending delayed{sceneState};
            delayed.compose(true);
            light.Position.x=1;
            CHECK(delayed.saveLight(3,&light));
            CHECK(SUCCEEDED(delayed.enableLight(dev,3,FALSE)));
            CHECK(delayed.applied==1&&delayed.delayedDisables==0);
            for(unsigned k=2;k<=65;++k){
                light.Position.x=float(k);
                CHECK(delayed.saveLight(3,&light));
                CHECK(SUCCEEDED(delayed.enableLight(dev,3,FALSE)));
                CHECK(SUCCEEDED(dev->GetLightEnable(3,&enabled))&&!enabled);
            }
            CHECK(delayed.applied==1&&delayed.delayedDisables==64);
            CHECK(delayed.skippedDisables==64);
            CHECK(SUCCEEDED(delayed.enableLight(dev,3,TRUE)));
            CHECK(delayed.applied==2&&!delayed.lightMask&&delayed.mergedLights==63);
            CHECK(SUCCEEDED(dev->GetLight(3,&light))&&light.Position.x==65);
            CHECK(SUCCEEDED(dev->GetLightEnable(3,&enabled))&&enabled);
            light.Position.x=66;
            CHECK(delayed.saveLight(3,&light));
            CHECK(SUCCEEDED(delayed.enableLight(dev,3,FALSE)));
            delayed.flush(dev);
            CHECK(delayed.applied==3&&!delayed.lightMask);
            CHECK(delayed.skippedDisables==64&&!delayed.disabledLights);
            delayed.compose(true);
            CHECK(SUCCEEDED(delayed.enableLight(dev,3,FALSE)));
            CHECK(delayed.skippedDisables==64);
            delayed.record(true);
            delayed.recordLight(2);
            delayed.recordLight(32);
            delayed.record(false);
            CHECK(delayed.recordedLights==4);
            CHECK(SUCCEEDED(delayed.enableLight(dev,3,FALSE)));
            CHECK(SUCCEEDED(delayed.enableLight(dev,3,FALSE)));
            CHECK(delayed.skippedDisables==65);
            IDirect3DStateBlock9* block=nullptr;
            CHECK(SUCCEEDED(dev->BeginStateBlock()));
            delayed.record(true);
            CHECK(SUCCEEDED(delayed.enableLight(dev,3,TRUE)));
            CHECK(SUCCEEDED(dev->EndStateBlock(&block))&&block);
            delayed.record(false);
            CHECK(delayed.recordedLights==8);
            LightBlock::attach(&block,dev,dev,delayed);
            IDirect3DDevice9* owner=nullptr;
            CHECK(SUCCEEDED(block->GetDevice(&owner))&&owner==dev);
            owner->Release();
            IUnknown* unk=nullptr;
            CHECK(SUCCEEDED(block->QueryInterface(IID_IUnknown,(void**)&unk))&&unk==block);
            unk->Release();
            CHECK(SUCCEEDED(delayed.enableLight(dev,3,FALSE)));
            CHECK(SUCCEEDED(block->Apply()));
            light.Position.x=67;
            CHECK(delayed.saveLight(3,&light));
            CHECK(SUCCEEDED(block->Capture())&&!delayed.lightMask);
            CHECK(SUCCEEDED(dev->GetLight(3,&light))&&light.Position.x==67);
            light.Position.x=68;
            CHECK(delayed.saveLight(3,&light));
            CHECK(SUCCEEDED(block->Apply())&&!delayed.lightMask);
            CHECK(SUCCEEDED(dev->GetLight(3,&light)));
            // The block recorded LightEnable only. Position must retain the newer write.
            CHECK(light.Position.x==68);
            block->Release();
            CHECK(SUCCEEDED(dev->GetLightEnable(3,&enabled))&&enabled);
            CHECK(SUCCEEDED(delayed.enableLight(dev,3,FALSE)));
            CHECK(SUCCEEDED(dev->GetLightEnable(3,&enabled))&&!enabled);
            CHECK(delayed.skippedDisables==65);
            delayed.allowStateBlocks();
            CHECK(SUCCEEDED(dev->LightEnable(3,TRUE)));
            CHECK(SUCCEEDED(delayed.enableLight(dev,3,FALSE)));
            CHECK(delayed.skippedDisables==65);
            CHECK(SUCCEEDED(dev->GetLight(3,&light))&&light.Position.x==68);
            CHECK(SUCCEEDED(dev->GetLightEnable(3,&enabled))&&!enabled);
        }
        CHECK(cameraDirty);
        cameraDirty=false;
        D3DMATRIX view=sceneState.view, projection=sceneState.projection;
        CHECK(scene.saveTransform(D3DTS_VIEW,view,cameraDirty)&&!cameraDirty);
        CHECK(scene.saveTransform(D3DTS_PROJECTION,projection,cameraDirty)&&!cameraDirty);
        CHECK(scene.saveTransform(D3DTS_TEXTURE0,m,cameraDirty)&&!cameraDirty);
        CHECK(scene.matrixMask==7);
        view._12=-0.f;
        CHECK(scene.saveTransform(D3DTS_VIEW,view,cameraDirty)&&cameraDirty);
        CHECK(!std::memcmp(&sceneState.view,&view,sizeof(view)));
        cameraDirty=false;
        projection._43=37.f;
        CHECK(scene.saveTransform(D3DTS_PROJECTION,projection,cameraDirty)&&cameraDirty);
        m._41=111.f;
        CHECK(SUCCEEDED(scene.saveWorld(m))&&sceneState.world._41==111.f);
        m._41=222.f;
        CHECK(SUCCEEDED(scene.saveWorld(m))&&sceneState.world._41==222.f);
        scene.flush(dev);
        CHECK(!scene.transformDirty&&!scene.matrixMask&&scene.applied==30);
        CHECK(SUCCEEDED(dev->GetTransform(D3DTS_WORLD,&m))&&m._41==222.f);
        CHECK(SUCCEEDED(dev->GetTransform(D3DTS_PROJECTION,&m))&&m._43==37.f);
    }
    {
        IDirect3DTexture9* tx=nullptr;
        CHECK(SUCCEEDED(dev->CreateTexture(160,120,1,D3DUSAGE_RENDERTARGET,D3DFMT_A8R8G8B8,D3DPOOL_DEFAULT,&tx,nullptr)));
        IDirect3DSurface9* target=nullptr;
        CHECK(SUCCEEDED(tx->GetSurfaceLevel(0,&target)));
        ResolvePass pass;
        auto sample=[&](U tick,U zone,bool direct,bool full,U flags=0u){
            pass.start(zone,tick,42,direct);
            pass.target(target,true,160,120);
            pass.cleared(0,D3DCLEAR_TARGET,flags);
            for(unsigned k=0;k<47;k++)pass.mesh(D3DPT_TRIANGLELIST,true,0x112,true);
            pass.target(nullptr,false,160,120);
            pass.bound(0,tx);
            pass.sample(tx,full);
            return pass.finish(true);
        };
        CHECK(ResolvePass::resolve(0x104,24,D3DPT_TRIANGLESTRIP,2));
        CHECK(!ResolvePass::resolve(0x104,24,D3DPT_TRIANGLEFAN,2));
        CHECK(!ResolvePass::resolve(0x142,24,D3DPT_TRIANGLESTRIP,2));
        CHECK(!ResolvePass::resolve(0x104,24,D3DPT_TRIANGLESTRIP,3));
        for(U i=1;i<=3;i++)CHECK(sample(i,7,true,true)&&!pass.now.saved);
        CHECK(sample(4,7,true,true)&&pass.now.saved==47);
        CHECK(sample(5,7,true,true,64)&&!pass.now.saved);
        for(U i=6;i<=8;i++)CHECK(sample(i,7,true,true)&&!pass.now.saved);
        CHECK(sample(9,8,true,true)&&!pass.now.saved);
        CHECK(sample(10,8,true,true)&&!pass.now.saved);
        CHECK(sample(11,8,true,true)&&!pass.now.saved);
        CHECK(sample(12,8,false,true)&&!pass.now.saved);
        for(U i=13;i<=15;i++)CHECK(sample(i,8,true,true)&&!pass.now.saved);
        CHECK(sample(17,8,true,true)&&!pass.now.saved);
        CHECK(sample(18,8,true,true)&&!pass.now.saved);
        CHECK(sample(19,8,true,true)&&!pass.now.saved);
        CHECK(!sample(20,8,true,false)&&pass.now.saved==47);
        for(U i=21;i<=26;i++)CHECK(sample(i,8,true,true)&&!pass.now.saved);
        CHECK(SUCCEEDED(tx->FreePrivateData(ResolvePass::id)));
        for(U i=27;i<=29;i++)CHECK(sample(i,8,true,true)&&!pass.now.saved);
        ResolvePass saved=pass;
        pass.prior.texture+=1;
        CHECK(sample(30,8,true,true)&&!pass.now.saved&&pass.streak==1);
        pass=saved;
        pass.start(8,30,43,true);
        CHECK(pass.streak==0);
        pass=saved;
        pass.start(8,30,42,true);
        pass.target(target,true,160,120);
        pass.cleared(0,D3DCLEAR_TARGET,0);
        CHECK(!pass.mesh(D3DPT_TRIANGLELIST,true,0x142,true));
        CHECK(pass.finish(true)&&!pass.streak);
        pass.start(8,31,42,true);
        pass.target(target,true,160,120);
        CHECK(!pass.mesh(D3DPT_TRIANGLELIST,true,0x112,true));
        CHECK(pass.finish(true)&&!pass.streak);
        for(U i=32;i<=39;i++)CHECK(sample(i,8,true,false)&&!pass.now.saved);
        for(U i=40;i<=42;i++)CHECK(sample(i,8,true,true)&&!pass.now.saved);
        CHECK(!sample(43,8,true,false)&&pass.cooling()&&pass.now.saved==47);
        for(U i=44;i<=58;i++)CHECK(sample(i,8,true,true)&&!pass.now.saved);
        CHECK(sample(59,8,true,false)&&!pass.now.saved);
        for(U i=60;i<=91;i++)CHECK(sample(i,8,true,true)&&!pass.now.saved);
        CHECK(!pass.cooling()&&pass.resumed==1);
        CHECK(sample(92,8,true,true)&&pass.now.saved==47);
        CHECK(!sample(93,8,true,false)&&pass.cooling()&&pass.now.saved==47);
        for(U i=94;i<=160;i++)CHECK(sample(i,8,true,true)&&!pass.now.saved);
        CHECK(pass.cooling()&&pass.resumed==1);
        for(U i=161;i<=163;i++)CHECK(sample(i,9,true,true)&&!pass.now.saved);
        CHECK(sample(164,9,true,true)&&pass.now.saved==47);
        target->Release();tx->Release();
    }
    Residency cache;
    for(int i=0;i<8;i++)CHECK(!cache.ready(0,true,1));
    for(int i=0;i<12;i++)CHECK(!cache.ready(1,true,0));
    CHECK(!cache.ready(1,false,2));
    for(int i=0;i<4;i++)CHECK(!cache.ready(1,true,2));
    CHECK(cache.ready(1,true,2));
    for(int i=0;i<20;i++)CHECK(!cache.ready(1,true,2));
    for(int i=0;i<4;i++)CHECK(!cache.ready(2,true,1));
    CHECK(cache.ready(2,true,1));
    for(unsigned t=0;t<40;++t)CHECK(!cache.ready(2,false,2,31000+t,false));
    for(unsigned t=0;t<5;++t)CHECK(!cache.ready(2,true,2,32000+t));
    for(unsigned t=0;t<3;++t)CHECK(!cache.ready(2,false,2,33000+t,true));
    for(unsigned t=0;t<4;++t)CHECK(!cache.ready(2,true,2,34000+t));
    CHECK(!cache.ready(2,true,1,34500));
    CHECK(cache.ready(2,true,2,35000));
    for(unsigned t=0;t<3;++t)CHECK(!cache.ready(2,false,2,36000+t,true));
    for(unsigned t=0;t<8;++t)CHECK(!cache.ready(2,true,2,37000+t));
    CHECK(cache.ready(2,true,2,65000));
    CHECK(!cache.ready(2,true,2,99000));
    CHECK(SUCCEEDED(dev->CreateTexture(16,16,1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&texture,nullptr)));
    D3DLOCKED_RECT pixels{};
    CHECK(SUCCEEDED(texture->LockRect(0,&pixels,nullptr,0)));
    *static_cast<DWORD*>(pixels.pBits)=0x10203040u;
    CHECK(SUCCEEDED(texture->UnlockRect(0)));
    texture->PreLoad();
    CHECK(SUCCEEDED(dev->EvictManagedResources()));
    CHECK(SUCCEEDED(texture->LockRect(0,&pixels,nullptr,D3DLOCK_READONLY)));
    CHECK(*static_cast<DWORD*>(pixels.pBits)==0x10203040u);
    CHECK(SUCCEEDED(texture->UnlockRect(0)));
    texture->Release();
    Pending::States<272> sparse;
    sparse.set(31,2);sparse.set(32,3);sparse.set(31,7);
    unsigned reads=0;
    auto visit=[&](unsigned k,DWORD n){reads+=k+n;};
    sparse.applyOne(31,visit);sparse.applyOne(31,visit);
    sparse.applyOne(272,visit);sparse.applyOne(~0u,visit);
    CHECK(reads==38);
    sparse.apply(visit);
    CHECK(reads==73);
    for(unsigned a=0;a<272;a++)sparse.set(271-a,10+a);
    unsigned seen=0;
    sparse.apply([&](unsigned k,DWORD n){if(k==seen&&n==281u-k)++seen;});
    sparse.apply([&](unsigned,DWORD){++seen;});
    CHECK(seen==272);
    dev->Release();api->Release();DestroyWindow(win);
    std::puts("Buffer mirrors: real D3D9 write, discard, no-overwrite, binding lifetime, identity and release passed");
}
