#pragma once
#include "Seams.hpp"
#include "SpawnFocus.hpp"
#include "Spectral.hpp"
#include "HandContact.hpp"

namespace world3d {
// The ordinary actor gate is intentionally conservative for crossings.
// A fast step can exceed it when two engine updates arrive very close
// together. Only the followed body can borrow the measured camera motion.
// Reject turns, zoom, missing samples and large corrections.
struct ViewStep {
    Vec shift{};
    float range=0;
    bool valid=false;
    // A long frame on a slow device can contain a whole stride. Only a
    // centred, unchanged outfit with matching camera displacement may use
    // the extended radius. Keep normal NPC and teleport gates separate.
    static constexpr U maximumSpan=420;
    static constexpr float limit=72.f;
    static float radius(U ms){return std::min(limit,3.5f+.24f*float(ms));}
    static Vec forward(const Matrix& m){return {m.a[2],m.a[6],m.a[10]};}
    void measure(const Matrix& old,const Frame& f,U span){
        if(span<12||span>maximumSpan)return;
        const Vec a=forward(old),b=forward(f.view);
        if(std::abs(a.length2()-1.f)>.002f||std::abs(b.length2()-1.f)>.002f||
           (b-a).length2()>.0004f)return;
        shift=eye(f.view)-eye(old);
        range=shift.x*shift.x+shift.y*shift.y;
        const float reach=radius(span);
        valid=range>=36.f&&range<reach*reach&&std::abs(shift.z)<4.f;
    }
    bool agrees(Vec step)const{
        if(!valid)return false;
        Vec d=step-shift;
        const auto limit=std::clamp(range*.185f,3.2f*3.2f,6.25f*6.25f);
        return d.x*d.x+d.y*d.y<=limit&&std::abs(d.z)<=3.4f;
    }
};
struct Focus {
    U epoch=0,generation=0,time=0,identity=0;
    Vec where{};
    Outfit outfit;
    Matrix previous{};
    float floor=0;
    bool acquired=false,adjacent=false,onFloor=false;
    enum Miss : U { Empty=0, Appearance=1, Gate=2, Range=3, Found=4 };
    Miss reason=Empty;
    SpawnFocus spawn;

    Figure* choose(std::vector<Figure>& figures,const Matrix& vp,const Frame& f){
        const U span=f.time-time;
        if(epoch!=f.epoch||generation!=f.generation||span>ViewStep::maximumSpan)acquired=false;
        if(!acquired||!adjacent)spawn.count=0;
        Figure* winner=nullptr;
        ViewStep camera;
        if(acquired&&adjacent)camera.measure(previous,f,span);
        const float gate=acquired?.036f:.016f;
        float best=gate+.0021f,runner=1.f;
        bool linked=false;
        const SpawnFocus::Origin* donor=nullptr;
        reason=Empty;
        const float reach=std::min(55.f,3.5f+.155f*float(span));
        const float stride=ViewStep::radius(span);
        for(auto& g:figures) {
            g.place(vp);
            g.follow=false;g.linkSpan=0;g.keepFloor=false;g.together=false;g.priorSlot=SpawnFocus::none;
            const float size=g.body.size().z;
            if(g.skin.family==Skin::Actor||size<9.f||size>=36.f)continue;
            Vec p=project(vp,g.body.center());
            if(!(p.z>1.f))continue;
            reason=std::max(reason,Appearance);
            auto* source=spawn.count&&camera.valid?spawn.unique(g):nullptr;
            const bool changed=acquired&&!source&&g.identity!=identity;
            if(changed&&(!camera.valid||!outfit.agrees(g.outfit)))continue;
            float x=p.x/p.z,y=p.y/p.z-.04f;
            float d=x*x+y*y*.36f;
            reason=std::max(reason,Gate);
            if(!(d<gate))continue;
            bool confirm=false;
            if(acquired){
                reason=Range;
                Vec delta=g.anchor-(source?source->anchor:where);
                float range=delta.x*delta.x+delta.y*delta.y;
                confirm=d<.016f&&range<stride*stride&&camera.agrees(delta);
                if(confirm&&(span>360||range>=55.f*55.f||camera.range>=55.f*55.f)){
                    const auto residual=delta-camera.shift;
                    confirm=!changed&&d<.008f&&(source||outfit.agrees(g.outfit))&&residual.length2()<16.f;
                }
                if(!confirm&&(changed||range>reach*reach||(source&&g.identity!=identity)))continue;
                if(d>=.016f&&(span>255||range>.36f*reach*reach||std::abs(delta.z)>5.f))continue;
                // Prefer an actor moving with the camera over an identical
                // stationary neighbour. Never project these measurements
                // forward or apply the camera delta to any world position.
                if(confirm)d+=.001f*(delta-camera.shift).length2()/40.f;
                else d+=.002f*range/(reach*reach)+(camera.valid?.0015f:0.f);
            }
            if(d<best){runner=best;best=d;winner=&g;linked=confirm;donor=confirm?source:nullptr;}
            else if(d<runner)runner=d;
        }
        if(linked&&runner-best<.00015f)winner=nullptr;
        if(winner){
            winner->keepFloor=acquired&&adjacent&&span<=ViewStep::maximumSpan&&
                (linked||(winner->anchor-where).length2()<3.f*3.f);
            if(linked){
                winner->linkSpan=span;
                winner->linkFrom=donor?donor->identity:identity;
                if(donor)winner->priorSlot=donor->slot;
            }
            if(!acquired||(spawn.count&&!linked))spawn.remember(figures,*winner);
            else spawn.count=0;
            epoch=f.epoch;generation=f.generation;time=f.time;
            previous=f.view;outfit=winner->outfit;
            identity=winner->identity;where=winner->anchor;acquired=true;
            reason=Found;winner->follow=true;
        }
        adjacent=winner!=nullptr;
        return winner;
    }
};
struct Plan {
    Spectral spectral;
    HandContact hands;
    MeshPool pool;
    VolumeCache volumes;
    SurfaceIndex surfaces;
    SkinIndex skins;
    Seams seams;
    U supported=0;
    float groundZ=0;
    bool measuredFloor=false;
    Vec floorPoint{},gradient{};
    Focus focus;
    std::vector<Piece> items;
    std::vector<Figure> figures;
    Vec hero{};
    U culled=0,merged=0,held=0;
    bool focused=false;

    // A projecting canopy or the tip of a prop can overlap the figure without
    // belonging to it. Test the rigid transform's mount point against the
    // unexpanded body. Previously attached gear must never grow this region.
    int attachment(const Piece& item,const Mesh& mesh,const Byte* bytes=nullptr){
        HandContact::Test grip;
        const Vec joint=point(mesh.model,{});
        const Vec size=item.bounds.size();
        if(std::max({size.x,size.y,size.z})>38.f)return -1;
        float best=1.e10f,next=best;int owner=-1;
        for(U i=0;i<figures.size();++i){
            const auto& g=figures[i];
            if(!item.rect.touches(g.silhouette))continue;
            const Vec extent=g.body.size();
            if(extent.z<2.f||extent.z>55.f)continue;
            Vec d=joint-g.anchor;
            const float reach=std::clamp(extent.z*.42f,3.2f,7.75f);
            const float outside=std::max({0.f,-d.z,d.z-extent.z});
            if(outside>std::min(3.f,extent.z*.21f)||d.x*d.x+d.y*d.y>reach*reach)continue;
            const Vec middle=item.bounds.center()-g.body.center();
            const float extentLimit=reach+std::min(3.f,.16f*extent.z);
            if(middle.x*middle.x+middle.y*middle.y>extentLimit*extentLimit||
               std::abs(middle.z)>extent.z*.5f+3.f)continue;
            if(g.skin.human()&&!(mesh.flags&Blend))grip.measure(hands,i,mesh,bytes,joint);
            const float distance=d.x*d.x+d.y*d.y+outside*outside*4.f+
                    .07f*(middle.x*middle.x+middle.y*middle.y)+.018f*middle.z*middle.z;
            if(distance<best){next=best;best=distance;owner=int(i);}
            else next=std::min(distance,next);
        }
        // Keep ambiguous pieces at the exact submitted world position.
        return grip.owner(next<best*1.12f+.25f?-1:owner);
    }
    int grouping(const Piece& item,U core=0,U identity=0)const{
        Vec p=item.bounds.center();
        float best=1e10f;
        int target=-1;
        float typedBest=best;
        int typedTarget=-1;
        int extended=-1;
        for(int i=0;i<int(figures.size());++i){
            const auto& g=figures[i];
            if(item.skin.conflicts(g.skin))continue;
            Vec v=p-(g.core?g.pivot:g.bounds.center());
            if(core&&g.core){
                // Multiple passes over the exact same body share one root.
                // Two instances of an identical model have independent roots.
                if(core==g.core&&identity==g.coreIdentity){
                    if(v.length2()<.0001f)return i;
                    continue;
                }
                if(core>=3||g.core>=3)continue;
                if(core!=g.core&&std::abs(v.z)>2.25f)continue;
                if(v.x*v.x+v.y*v.y>9.f)continue;
            }
            Vec radius=g.bounds.size()*.5f;
            constexpr float limit=4.5f;
            float x=std::max(0.f,std::abs(v.x)-std::min(radius.x,4.f));
            float y=std::max(0.f,std::abs(v.y)-std::min(radius.y,4.f));
            float z=std::max(0.f,std::abs(p.z-g.bounds.center().z)-radius.z);
            if(z>10.f)continue;
            if(x*x+y*y>limit*limit){
                // An outstretched limb may miss the conventional bounds.
                // Only an unambiguous root of the same packaged skeleton
                // can claim it. Do not chain reach through other limbs.
                if(!core&&g.core==5&&item.skin.family==Skin::Actor&&
                   g.skin.family==Skin::Actor&&g.skin.rig&&item.skin.slot==Skin::Gear&&
                   v.x*v.x+v.y*v.y<=g.reach2&&std::abs(v.z)<=10.f&&
                   (!item.skin.resource||!g.skin.resource||item.skin.resource==g.skin.resource))
                    extended=extended==-1?i:-2;
                continue;
            }
            float d=v.x*v.x+v.y*v.y+z*z*.15f;
            if(g.core)d+=v.z*v.z*.06f;
            if(item.skin.known()&&g.skin.family==item.skin.family){
                d*=.24f;
                if(g.core>=3&&d<typedBest){typedTarget=i;typedBest=d;}
            }
            if(d<best){target=i;best=d;}
        }
        // Some NPC outfits reuse the same pieces as the player without
        // sharing the player's skeleton. Retain the spatial fallback when
        // the only compatible authored root is a distant neighbour.
        if(target<0&&extended>=0)return extended;
        return typedTarget>=0&&typedBest<=best+1.f?typedTarget:target;
    }
    void assemble(const Mesh* list,U count,const Byte* src=nullptr){
        // Seed authored roots first. Legs keep their identity throughout
        // a running stride, including frames where they are wider than tall.
        bool layered=false;
        seams.active=0;
        for(int pass=0;pass<(layered?5:3);++pass){
            if(pass==1&&src){
                seams.begin(figures);
                if(seams.active)for(U j=0;j<count;++j)if(items[j].actor)
                    seams.add(skins,items[j],list[j],pool.at(src,list[j]));
                // Keep the remaining passes even if the lookup budget runs out.
                layered=seams.active!=0;
            }
            for(U j=0;j<count;j++){
                const Mesh& m=list[j];Piece& p=items[j];
                if(m.source!=2||!p.visible||p.actor||p.skin.family==Skin::Scenery)continue;
                U kind=p.skin.known()?(p.skin.slot==Skin::Main?
                        (p.skin.companion()?4:p.skin.human()?3:5):0):Figure::root(m,p.bounds);
                int priority=kind>=3?0:(kind?1:2);
                if(priority==2&&layered){
                    if(p.skin.slot==Skin::Head||p.skin.slot==Skin::Boot)priority=3;
                    else if(p.skin.slot!=Skin::Body)priority=4;
                }
                if(pass!=priority)continue;
                int k=grouping(p,kind,m.identity);
                if(seams.active&&pass>=2)
                    k=seams.owner(skins,p,m,pool.at(src,m),k,figures);
                if(k<0){
                    k=int(figures.size());
                    Figure& g=figures.emplace_back();
                    if(kind){
                        g.core=kind;g.coreIdentity=m.identity;g.pivot=p.bounds.center();
                        if(kind==5){
                            Vec size=p.bounds.size();
                            float reach=std::min(12.f,2.f*std::max({size.x,size.y,size.z}));
                            g.reach2=reach*reach;
                        }
                    }
                }
                p.actor=true;p.group=U(k);
                figures[k].add(p,m);
            }
            // Only a completed layer can own the next one. Otherwise two
            // identical torsos could match each other instead of their legs.
            if(seams.active&&(pass==2||pass==3))for(U j=0;j<count;++j){
                auto& p=items[j];
                if(!p.actor||!p.skin.skeleton())continue;
                if((pass==2&&p.skin.slot==Skin::Body)||(pass==3&&p.skin.slot==Skin::Head))
                    seams.add(skins,p,list[j],pool.at(src,list[j]));
            }
        }
    }
    bool build(const Byte* src,const Frame& f,const Matrix& vp,int w,int h,MeshPool arena={}){
        pool=arena;volumes.begin(f,arena);surfaces.begin(f,arena);
        supported=0;groundZ=0;measuredFloor=false;
        items.clear();figures.clear();items.resize(f.count);
        culled=merged=held=0;focused=false;hero={};
        // A skinned mesh may be submitted in several material passes. Positions,
        // index order and texture coordinates are immutable for this frame only.
        // Leave all materials, visibility decisions after assembly and draw calls intact.
        static_assert(maxCalls<=65535);
        std::array<uint16_t,256> poses{};
        auto list=reinterpret_cast<const Mesh*>(src+sizeof(Frame));
        for(U j=0;j<f.count;j++){
            const Mesh& m=list[j];
            if(!valid(m,f,pool)||!finite(m.model))return false;
            if(m.source==2&&m.start<capacity){
                auto& entry=poses[((m.start>>2)*2654435761u)>>24];
                if(entry){
                    const Mesh& prior=list[entry-1];
                    if(m.start==prior.start&&m.vertices==prior.vertices&&
                       m.triangles==prior.triangles&&m.fvf==prior.fvf&&same(m.model,prior.model)){
                        items[j]=items[entry-1];
                        if(!items[j].visible)++culled;
                        continue;
                    }
                }
                entry=uint16_t(j+1);
            }
            Volume obj;
            if(!volumes.read(src,m,obj))return false;
            Piece& p=items[j];
            p.projectTo(vp,obj,m.model);
            if(!p.visible){++culled; continue;}
            if(m.source==2)p.skin=skins.identify(src,m,pool,&p.topology,&p.textureLayout);
        }
        assemble(list,f.count,src);
        spectral.begin(skins,src,list,items,pool);
        hands.begin(skins,src,list,items,pool,figures.size());
        Figure* tracked=focus.choose(figures,vp,f);
        if(tracked){focused=true;hero=tracked->body.center();}
        for(U j=0;j<f.count;++j){
            auto& p=items[j];const auto& m=list[j];
            if(!p.visible||m.source!=0||m.fvf!=0x112)continue;
            if((m.flags&Blend)&&(spectral.pass.empty()||!Spectral::additive(m)))continue;
            int i=attachment(p,m,pool.at(src,m));
            if(i<0||((m.flags&Blend)&&!spectral.accepts(U(i),m)))continue;
            p.actor=true;p.group=U(i);figures[i].add(p,m);++held;
        }
        U budget=32000;
        auto support=[&](Figure& g){
            if(g.body.size().z<2.f||g.body.size().z>55.f||g.center.z<1.f)return;
            const float* prior=g.follow&&g.keepFloor&&focus.onFloor?&focus.floor:nullptr;
            if(Support::locate(g.anchor,src,list,items,pool,budget,g.follow?&gradient:nullptr,prior,&surfaces)){
                ++supported;g.supported=true;
                g.center=project(vp,g.anchor);
            }
        };
        if(tracked){
            support(*tracked);
            measuredFloor=tracked->supported;
            if(measuredFloor){floorPoint=tracked->anchor;groundZ=floorPoint.z;}
        }
        focus.onFloor=measuredFloor;
        focus.floor=groundZ;
        for(auto& g:figures)if(&g!=tracked&&budget)support(g);
        // Observe the followed player first, then nearby actors. A lifted
        // model, a prone body or a rigid attachment is never forced down.
        U footBudget=32768;
        for(bool primary:{true,false})for(U j=0;j<f.count&&footBudget;++j){
            const auto& p=items[j];const auto& m=list[j];
            if(!p.actor||m.source!=2||p.group>=figures.size())continue;
            auto& g=figures[p.group];
            if(!g.supported||g.follow!=primary||std::abs(g.anchor.z-g.body.lo.z)>.7f||
               p.bounds.lo.z>g.body.lo.z+.42f||g.body.size().z<3.5f)continue;
            g.feet.sample(src,m,vp,pool,g.body,footBudget);
        }
        if(focused) {
            Vec from=eye(f.view);
            for(U j=0;j<f.count;j++){
                Piece& p=items[j];
                if(!p.visible||p.actor||list[j].source==3||p.bounds.hi.z<hero.z-3.f)continue;
                // Side branches near the camera may not cross any of the
                // centre rays but can still cover an entire side of the screen.
                if (list[j].source==0 && p.bounds.hi.z>hero.z+6.f &&
                    (list[j].flags&Blend) && from.x>=p.bounds.lo.x-2.f && from.x<=p.bounds.hi.x+2.f &&
                    from.y>=p.bounds.lo.y-2.f && from.y<=p.bounds.hi.y+2.f &&
                    from.z>=p.bounds.lo.z-2.f && from.z<=p.bounds.hi.z+2.f) {
                    p.cover=true;
                    continue;
                }
                const auto& r=p.rect;
                if(r.l>.54f||r.r<.46f||r.t>.59f||r.b<.455f)continue;
                auto* cells=surfaces.find(list[j]);
                p.cover=p.obscures(src,list[j],from,hero,pool,cells)
                        ||p.obscures(src,list[j],from,hero+Vec{2,2,4},pool,cells)
                        ||p.obscures(src,list[j],from,hero-Vec{2,2,4},pool,cells);
            }
        }
        for(auto& group:figures){
            group.rect.align(w,h);
        }
        return true;
    }
};
} // namespace world3d
