#pragma once
// Aggregate performance data only. No screen content belongs in these
// performance counters. Clock queries are costly under x86 translation.
// Only an explicit profiling build samples every eighth frame.
namespace world3d {
inline uint64_t micros(){
    static const LONGLONG hz=[](){LARGE_INTEGER f{};QueryPerformanceFrequency(&f);return f.QuadPart;}();
    LARGE_INTEGER t{};
    if(hz>0 && QueryPerformanceCounter(&t)){
        return uint64_t(t.QuadPart/hz)*1000000+uint64_t(t.QuadPart%hz)*1000000/hz;
    }
    return uint64_t(GetTickCount())*1000;
}
struct FrameCosts {
#ifdef WORLD3D_PROFILE_CALLS
    static constexpr bool instrumented=true;
#else
    static constexpr bool instrumented=false;
#endif
    static uint64_t stamp(){return instrumented?micros():0;}
    struct Record {
        U key, flags, texture, format, count, triangles, row, blend, matrix;
    };
    Record types[36]{};
    U count=0,worldUs=0,screenUs=0,batchUs=0,otherUs=0,primitives=0,fromStream=0;
    U hudStage=0,auxCalls=0,auxTime=0,auxClears=0;
    U firstHudWrites=0, firstHudApplied=0, lastHudWrites=0, lastHudApplied=0;
    uint64_t firstPanel=0,lastPanel=0;
    void panel(U writes,U applied){
        if(!instrumented||!enabled)return;
        lastPanel=micros();
        if(!firstPanel){firstPanel=lastPanel;firstHudWrites=writes;firstHudApplied=applied;}
        lastHudWrites=writes;lastHudApplied=applied;
    }
    bool enabled=false;
    void start(U n){
        if(instrumented&&(n&7)==0){*this=FrameCosts{};enabled=true;}
        else enabled=false;
    }
    uint64_t begin()const{return instrumented&&enabled?micros():0;}
    void add(U& out,uint64_t then)const{if(instrumented&&enabled)out+=U(micros()-then);}
    void ui(IDirect3DDevice9* real,const Bindings& state,D3DPRIMITIVETYPE kind,U stride,U tri,bool indexed,bool streamed,
            IDirect3DBaseTexture9* const* binding=nullptr){
        if(!instrumented||!enabled)return;
        U key=state.fvf|(stride<<16)|(U(kind)<<24)|(streamed?0x40000000u:0)|(indexed?0x80000000u:0);
        D3DSURFACE_DESC info{};
        IDirect3DBaseTexture9* tx=nullptr;
        if(binding)tx=*binding;
        else real->GetTexture(0,&tx);
        if(tx&&tx->GetType()==D3DRTYPE_TEXTURE)
            static_cast<IDirect3DTexture9*>(tx)->GetLevelDesc(0,&info);
        if(!binding&&tx)tx->Release();
        U shape=info.Width|(info.Height<<16),op=state.flags();
        U blend=(state.state[D3DRS_SRCBLEND]&255)|((state.state[D3DRS_DESTBLEND]&255)<<8)|
            ((state.stage[D3DTSS_COLOROP]&255)<<16)|((state.stage[D3DTSS_ALPHAOP]&255)<<24);
        U matrix=state.projection._34<-.90f?1:state.projection._44==1?2:0;
        U units=(state.stage[D3DTSS_COLORARG1]&255)|((state.stage[D3DTSS_COLORARG2]&255)<<8)|
             ((state.stage[D3DTSS_ALPHAARG1]&255)<<16)|((state.stage[D3DTSS_ALPHAARG2]&255)<<24);
        ++primitives;
        if(streamed)++fromStream;
        for(U j=0;j<count;++j){
            Record& t=types[j];
            if(t.key==key&&t.flags==op&&t.texture==shape&&t.format==U(info.Format)&&t.row==units&&
               t.blend==blend&&t.matrix==matrix){
                ++t.count;t.triangles+=tri;return;
            }
        }
        if(count<36)types[count++]={key,op,shape,U(info.Format),1,tri,units,blend,matrix};
    }
    void publish(Control& page,U n,U shown,U wait,U cycles,U before,U world,U hud,U panels,U images,U map){
        if(!instrumented||!enabled)return;
        store(&page.profileStamp,0);
        store(&page.worldWorkUs,worldUs);
        store(&page.batches,cycles);
        store(&page.profileCount,count);
        store(&page.uiDrawUs,screenUs);
        store(&page.worldStateUs,batchUs);
        store(&page.otherUs,otherUs);
        store(&page.hudStageUs,hudStage);store(&page.auxiliaryDraws,auxCalls);
        store(&page.auxiliaryUs,auxTime);store(&page.auxiliaryClears,auxClears);
        store(&page.uiPrimitives,primitives);
        store(&page.uiFromStream,fromStream);
        store(&page.profileHud,shown);
        store(&page.clientUs,wait);
        static_assert(sizeof(types)==sizeof(page.profiles));
        std::memcpy(page.profiles,types,count*sizeof(Record));
        // Store a coherent sample only when the last two records are free.
        // Other page counters are overwritten between profiler frames.
        if(count<=34){
            const U extra[]={0x48554431,n,before,world,hud,panels,images,map,
                firstHudWrites,lastHudWrites-firstHudWrites,firstHudApplied,
                lastHudApplied-firstHudApplied,U(lastPanel-firstPanel),
                lastPanel?U(micros()-lastPanel):0,hudStage,auxTime,batchUs,worldUs};
            static_assert(sizeof(extra)==2*sizeof(Record));
            std::memcpy(page.profiles+34*9,extra,sizeof(extra));
        }
        store(&page.profileStamp,n);
    }
};
} // namespace world3d
