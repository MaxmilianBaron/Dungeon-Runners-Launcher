#pragma once
#include "Textures.hpp"
#include "MeshBank.hpp"
#include "BufferMirror.hpp"
#include "PipelineBindings.hpp"
#include <algorithm>
#include <limits>
namespace world3d {
struct Draw {
    D3DPRIMITIVETYPE kind;
    int base;
    UINT first,vertices,offset,tri;
    bool indexed;
};
static inline Matrix copyMatrix(const D3DMATRIX& source){
    Matrix m;
    std::memcpy(&m,&source,sizeof(m));
    return m;
}
struct Geometry {
#ifdef WORLD3D_NATIVE_WORLD
    U pendingIndices=0;
#endif
    MeshBank bank;
    U hits=0,misses=0,saved=0;
    struct Key{
        IDirect3DVertexBuffer9* vb;
        IDirect3DIndexBuffer9* ib;
        U start,first,n,offset,tri,step;
        bool operator==(const Key& k)const {
            return vb==k.vb&&ib==k.ib&&start==k.start&&first==k.first&&n==k.n&&
                offset==k.offset&&tri==k.tri&&step==k.step;
        }
        U hash()const {
            return mix(mix(mix(2166136261u,U(uintptr_t(vb)>>4)),U(uintptr_t(ib)>>4)),start^(offset<<8));
        }
    };
    struct Cached {Key k;U frame,start; U vbRev,ibRev,vbSerial,ibSerial,task;};
    Cached entries[2048]{};
    U reuse(const Cached& c,U bytes){
        // Only the first draw owns the in-place index conversion in Rust.
        // References keep pendingIndices at zero even for wide indices.
        saved+=align4(bytes);
        return c.start;
    }
    static bool indices(Byte* to,const void* from,const Draw& q,bool large){
        auto* out=reinterpret_cast<unsigned short*>(to);
        if(!from&&!q.indexed){
            for(U i=0;i<q.tri*3;++i)out[i]=static_cast<unsigned short>(i);
            return true;
        }
        if(!from)return false;
        if(!large&&!q.first){
            std::memcpy(out,from,q.tri*6);
            return true;
        }
        for(U j=0;j<q.tri*3;++j) {
            U i=(large?static_cast<const U*>(from)[j]:static_cast<const uint16_t*>(from)[j])-q.first;
            if(i>=q.vertices)return false;
            out[j]=static_cast<uint16_t>(i);
        }
        return true;
    }
    U copy(Byte* ptr, Frame& f,const Bindings& d,Draw q){
#ifdef WORLD3D_NATIVE_WORLD
        pendingIndices=0;
#endif
        U step=stride(d.fvf);
        if(q.kind!=D3DPT_TRIANGLELIST||!q.tri||q.tri>maxTris||step==0||d.stride!=step||
           !d.stream||(q.indexed&&!d.indices)||q.vertices<3||q.vertices>maxVerts)return 0;
        int64_t start=int64_t(q.base)+q.first;
        if(start<0||start>0x7fffffffu||uint64_t(start)*step+d.streamOffset>0xffffffffu)return 0;
        U off=U(start)*step+d.streamOffset;
        Key k{d.stream,q.indexed?d.indices:nullptr,off,q.first,q.vertices,q.offset,q.tri,step};
        Cached& c=entries[k.hash()&2047];
        // The game streams multiple skeletons through the same vertex range,
        // even inside one scene. A buffer identity is only a candidate, never
        // proof of content. Compare both triangles and the just-skinned pose.
        const bool matching=c.frame==f.number&&c.k==k;
        bool candidate=q.indexed&&matching;
        U vbSize=q.vertices*step, length=align4(vbSize+q.tri*6);
        Mirror* vb=d.vertices;
        Mirror* ib=d.indices&&q.indexed?d.triangles:nullptr;
        const Byte* vertex=vb?vb->at(off,vbSize):nullptr;
        const Byte* index=(ib&&ib->step&&q.offset<=ib->window.size/ib->step)
            ?ib->at(ib->step*q.offset,ib->step*q.tri*3):nullptr;
#ifdef WORLD3D_NATIVE_WORLD
        // Sequential triangles have no source index buffer to validate.
        // Only transient draws preserve duplicate passes when sharing a start offset.
        if(!q.indexed&&d.fvf==0x142&&matching&&c.task==1&&vertex&&vb->serial==c.vbSerial&&
           (vb->window.revision==c.vbRev||sameGeometry(ptr,f,c.start,vertex,vbSize))){
            c.vbRev=vb->window.revision;
            ++hits;
            return reuse(c,length);
        }
#endif
        // A changed buffer revision requires a byte comparison.
        if(candidate&&vertex&&index&&vb->serial==c.vbSerial&&ib->serial==c.ibSerial){
            const bool sameVB=vb->window.revision==c.vbRev;
            const bool sameIB=ib->window.revision==c.ibRev;
            // Compare changed ranges directly against the first submission.
            // Wide and rebased indices are byte-identical only before conversion.
            const bool raw=c.task==3||c.task==2||(ib->step==2&&!q.first);
            const U indexBytes=ib->step*q.tri*3;
            if((sameIB||(raw&&sameGeometry(ptr,f,c.start+vbSize,index,indexBytes)))&&
               (sameVB||sameGeometry(ptr,f,c.start,vertex,vbSize))){
                c.vbRev=vb->window.revision;c.ibRev=ib->window.revision;
                hits+=2;
                return reuse(c,vbSize+(c.task==3?indexBytes:q.tri*6));
            }
            // A mismatch in a directly comparable range needs a new packet.
            if(raw||sameIB)candidate=false;
        }
        if(vertex&&index&&(d.fvf==0x112||d.fvf==0x152)&&
           (d.world._41!=0||d.world._42!=0||d.world._43!=0)){
            U pos=bank.reuse({vb->serial,ib->serial,vb->window.revision,ib->window.revision,
                    off,q.first,q.vertices,q.offset,q.tri,step},f.number,length,[&](Byte* out){
                if(!indices(out+vbSize,index,q,ib->step==4))return false;
                // Converted and rebased ranges were checked while storing each index.
                if(ib->step==2&&!q.first){
                    const auto* ids=reinterpret_cast<const uint16_t*>(out+vbSize);
                    for(U j=0;j<q.tri*3;++j)if(ids[j]>=q.vertices)return false;
                }
                std::memcpy(out,vertex,vbSize);
                if(q.tri&1u)std::memset(out+vbSize+q.tri*6,0,2);
                return true;
            });
            if(pos){hits+=2;return pos;}
        }
        if(length>frameSpace(f))return 0;
        Byte* dest=ptr+f.length;
        if(vertex){
            ++hits;std::memcpy(dest,vertex,vbSize);
        }else{
            ++misses;
            D3DVERTEXBUFFER_DESC vd{};
            if(FAILED(d.stream->GetDesc(&vd))||off>vd.Size||vbSize>vd.Size-off)return 0;
            void* v=nullptr;
            if(FAILED(d.stream->Lock(off,vbSize,&v,D3DLOCK_READONLY)))return 0;
            if(v)std::memcpy(dest,v,vbSize);
            d.stream->Unlock();
            if(!v)return 0;
        }
        U task=0;
        auto transfer=[&](const void* input,bool large){
#ifdef WORLD3D_NATIVE_WORLD
            if(!q.indexed){task=1;return q.vertices==q.tri*3;}
            // Send a dynamic INDEX32 range to the mobile consumer as-is.
            // Leave room for later draws and HUD surfaces on a busy frame.
            if(input&&large&&vbSize+q.tri*12+MiB<=frameSpace(f)){
                length=vbSize+q.tri*12;
                std::memcpy(dest+vbSize,input,q.tri*12);
                task=3;
                return true;
            }
            if(input&&!large&&q.first){
                std::memcpy(dest+vbSize,input,q.tri*6);
                task=2;
                return true;
            }
#endif
            return indices(dest+vbSize,input,q,large);
        };
        if(index){
            ++hits;
            if(!transfer(index,ib->step==4))return 0;
        }else if(q.indexed){
            ++misses;
            D3DINDEXBUFFER_DESC id{};
            if(FAILED(d.indices->GetDesc(&id))||(id.Format!=D3DFMT_INDEX16&&id.Format!=D3DFMT_INDEX32))return 0;
            U size=id.Format==D3DFMT_INDEX16?2:4;
            if(q.offset>id.Size/size||q.tri*3>id.Size/size-q.offset)return 0;
            void* i=nullptr;
            if(FAILED(d.indices->Lock(size*q.offset,size*q.tri*3,&i,D3DLOCK_READONLY)))return 0;
            bool ok=transfer(i,size==4);
            d.indices->Unlock();
            if(!ok)return 0;
        }else if(!transfer(nullptr,false))return 0;
        if(candidate&&task==c.task&&sameGeometry(ptr,f,c.start,dest,
                    vbSize+q.tri*(task==3?12u:6u)))return reuse(c,length);
#ifdef WORLD3D_NATIVE_WORLD
        pendingIndices=task;
#else
        (void)task;
#endif
        U pos=f.length;
        c={k,f.number,pos,vertex?vb->window.revision:0u,index?ib->window.revision:0u,
           vertex?vb->serial:0u,index?ib->serial:0u,task};
        f.length+=length;
        return pos;
    }
};
struct Capture {
    Pipe pipe;
    HANDLE file=INVALID_HANDLE_VALUE,mapping=nullptr;
    Textures textures;
    Geometry geometry;
    Byte* ptr=nullptr;
    Frame f{};
    U epoch=0,number=0,heartbeat=0,pulse=0;
    U lastTime=0,lastNumber=0,skin=0,stall=0,uiCalls=0,requested=0;
    bool accepted=false, hud=true,reset=true;
    struct History{U frame,i;};
    History seen[4096]{};
    Capture()=default;
    Capture(const Capture&)=delete;
    ~Capture(){close();}
    void close(){
        pipe.release();
        if(pipe.data)UnmapViewOfFile(pipe.data);
        if(mapping)CloseHandle(mapping);
        if(file!=INVALID_HANDLE_VALUE)CloseHandle(file);
        ptr=nullptr;pipe=Pipe{};
        file=INVALID_HANDLE_VALUE;mapping=nullptr;
    }
    void open(){
        file=CreateFileA("Z:\\runtime\\world3d\\scene.dat",GENERIC_READ|GENERIC_WRITE,
            FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,
            OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(file==INVALID_HANDLE_VALUE)return;
        if(GetFileSize(file,nullptr)!=total){close();return;}
        mapping=CreateFileMappingA(file,nullptr,PAGE_READWRITE,0,0,nullptr);
        if(!mapping){close();return;}
        auto* data=static_cast<Byte*>(MapViewOfFile(mapping,FILE_MAP_WRITE,0,0,0));
        if(!pipe.attach(data)){
            if(data)UnmapViewOfFile(data);
            close();return;
        }
        reset=true;
    }
    void invalidate(){
        pipe.release();ptr=nullptr;reset=true;epoch=0;accepted=false;hud=true;
    }
    void begin(U now,U w,U h) {
        ++number;
        if(!number)++number;
        accepted=false;hud=true;ptr=nullptr;uiCalls=0;
        geometry.hits=geometry.misses=geometry.saved=0;
        geometry.bank.hits=geometry.bank.saved=0;
        if(!pipe.c && (number==1||number%30==0))open();
        auto* c=pipe.c;
        if(!c)return;
        U active=load(&c->epoch),beat=load(&c->heartbeat);
        if(beat!=heartbeat){heartbeat=beat;pulse=now;}
        if(active!=epoch){reset=true;epoch=active;}
        if(!active||!beat||now-pulse>1200){
            store(&c->blocking,0);
            return;
        }
        if(reset||textures.full){
            if(!pipe.clearImages()){store(&c->blocking,0);return;}
            textures.restart(pipe);
            geometry.bank.reset(pipe.data+bankStart);
            store(&c->bankBytes,0);
            reset=false;
        }
        ptr=pipe.beginWrite();
        if(!ptr){store(&c->skipped,load(&c->skipped)+1);store(&c->blocking,0);return;}
        requested=load(&c->options);
        accepted=load(&c->accept)==active && (requested&GeometryWorld)!=0;
        hud=!accepted||(requested&EngineHud)||now-skin>=175;
        f={};
        f.epoch=epoch;f.number=number;f.length=payload;
        f.viewWidth=w;f.viewHeight=h;f.time=now;
        f.generation=textures.generation;
        f.mode=accepted?GeometryWorld:0u;
    }
    bool submit(const Bindings& d,Draw q,IDirect3DDevice9* real,IDirect3DBaseTexture9* const* pendingLayer){
        if(!ptr||!d.worldSpace())return false;
        if(f.count==0){
            f.view=copyMatrix(d.view);f.projection=copyMatrix(d.projection);
            if(d.state[D3DRS_FOGENABLE]&&(d.state[D3DRS_FOGCOLOR]&0xffffff))
                f.horizon=d.state[D3DRS_FOGCOLOR]&0xffffff;
        }
        if(f.count+f.uiCount>=maxCalls){++f.dropped;return accepted;}
        U image=textures.image(pipe,d.texture,number);
        if(d.texture&&!image){++f.missing;return accepted;}
        U layer=0;
        // Fixed function effects blend two tile materials by vertex alpha.
        // A pending binding is authoritative, including null. Without it
        // the live binding can have been replaced by an effect's state block.
        if((d.fvf&D3DFVF_DIFFUSE)&&d.secondOp==D3DTOP_BLENDDIFFUSEALPHA){
            IDirect3DBaseTexture9* tx=pendingLayer?*pendingLayer:nullptr;
            if(!pendingLayer&&FAILED(real->GetTexture(1,&tx)))tx=nullptr;
            if(tx){
                U id=textures.image(pipe,tx,number);
                if(!pendingLayer)tx->Release();
                if(!id){++f.missing;return accepted;}
                layer=id|(U(D3DTOP_BLENDDIFFUSEALPHA)<<24);
            }
        }
        // Publish the first owner of a deferred index range only after both
        // materials were accepted. Later draws can share that range safely.
        U begin=geometry.copy(ptr,f,d,q);
        if(!begin){++f.dropped;return accepted;}
        const auto& pipeline=d.pipeline(requested);
        U bits=pipeline.flags,tint=d.state[D3DRS_TEXTUREFACTOR],ref=d.state[D3DRS_ALPHAREF]&255;
        Matrix model=copyMatrix(d.world);
#ifdef WORLD3D_NATIVE_WORLD
        // The native consumer resolves identity and role before planning.
        auto* calls=reinterpret_cast<Mesh*>(ptr+sizeof(Frame));
        U id=q.first,role=geometry.pendingIndices;
        f.mode|=NativeWorld|(requested&NativeMaterials);
#else
        U hash=mix(mix(2166136261u,begin),image);
        for(unsigned j=12;j<15;++j){
            U value;std::memcpy(&value,&model.a[j],4);hash=mix(hash,value);
        }
        auto* calls=reinterpret_cast<Mesh*>(ptr+sizeof(Frame));
        History& old=seen[(hash^(hash>>16))&4095];
        bool transient=d.fvf==0x142;
        if(!transient&&old.frame==number){
            const auto& m=calls[old.i];
            if(m.start==begin&&m.material==image&&same(m.model,model)&&
               m.flags==bits&&m.tint==tint&&m.ref==ref&&m.extra==layer){
                ++f.duplicate;
                return accepted;
            }
        }
        bool upright=d.world._41==0&&d.world._42==0&&d.world._43==0;
        U role=0;
        if(d.fvf==0x152||d.fvf==0x252){role=1;++f.terrain;}
        else if(transient){role=3;++f.effects;}
        else if(upright){role=2;++f.actors;}
        else ++f.props;
        U id=mix(mix(mix(mix(image,d.fvf),q.vertices),q.tri),q.first);
        old={number,f.count};
#endif
        calls[f.count++]={begin,q.vertices,q.tri,d.fvf,image,bits,tint,ref,id,role,pipeline.blend,layer,model};
#ifndef WORLD3D_NATIVE_WORLD
        f.triangles+=q.tri;
#endif
        return accepted;
    }
    void end(bool shown,U now,U sampled=0){
        if(!ptr)return;
        if(shown&&accepted)skin=now;
        auto& c=*pipe.c;
        if(!pipe.readyFor(epoch)){pipe.release();ptr=nullptr;return;}
        f.imageBytes=textures.bytes;f.materials=textures.count;f.vertexBytes=f.length-payload;
        f.hudCalls=uiCalls;
        f.hud=skin;
        // Motion samples belong to the beginning of the world pass. Retain
        // the start-of-step clock for measuring the full client workload.
        Frame submitted=f;
        if(sampled&&sampled-f.time<=now-f.time)submitted.time=sampled;
        std::memcpy(ptr,&submitted,sizeof(submitted));
        store(&c.blocking,accepted?epoch:0);
        store(&c.lost,f.dropped+f.missing);
        store(&c.images,f.materials);store(&c.imageBytes,f.imageBytes);
        store(&c.overlay,uiCalls);
        store(&c.captured,f.vertexBytes);store(&c.hud,skin);
        store(&c.unsupported,f.dropped);store(&c.materials,f.missing);store(&c.budget,f.time);
#ifndef WORLD3D_NATIVE_WORLD
        store(&c.seen,f.count);store(&c.world,f.triangles);store(&c.fallback,f.duplicate);
        store(&c.actorParts,f.actors);store(&c.terrain,f.terrain);store(&c.effect,f.effects);store(&c.prop,f.props);
#endif
        if(now-lastTime>=1000){
            store(&c.cpuTime,number-lastNumber);store(&c.fpsSpan,now-lastTime);
            lastTime=now;lastNumber=number;
        }
        store(&c.busyTime,now-f.time);
        store(&c.bufferHits,geometry.hits);store(&c.bufferMisses,geometry.misses);
        store(&c.bufferSpace,U(mirroredBytes));store(&c.bufferSaved,geometry.saved);
        store(&c.bankBytes,geometry.bank.size);store(&c.bankHits,geometry.bank.hits);
        store(&c.bankSaved,geometry.bank.saved);
        store(&c.joinedBytes,geometry.bank.collapsed);
        pipe.publish(f);ptr=nullptr;
    }
};
} // namespace world3d
