#pragma once
#include "ActionTrack.hpp"

namespace world3d {
// The same draw topology can occur in several models. Test both ends of
// the movement with vertices outside the landmark set. In a tie require
// agreement along the whole visible trajectory, including rotation.
struct VariantFit {
    static constexpr float invalid=1.e6f;
    static bool equivalent(const ActionTrack& a,const ActionTrack& b,ActionBook::Mask used){
        if(!used.any()||a.count!=b.count)return false;
        for(U j=0;j<ActionBook::limit;j++)if(used[j]){
            if(j>=a.width||j>=b.width)return false;
            for(U k=1;k<a.count;k++){
                const auto& x=a.knots[k][j];
                const auto& y=b.knots[k][j];
                // Bound disagreement after the same endpoint correction
                // used by the shader. Ignore a constant bind offset.
                float f=a.phase(k);
                for(U row:{0u,4u,8u}){
                    auto residual=[&](U i){
                        return std::abs((x.a[i]-y.a[i])-f*(a.endpoint()[j].a[i]-b.endpoint()[j].a[i]));
                    };
                    float bound=residual(row+3);
                    for(U col=0;col<3;col++){
                        if(!(std::abs(x.a[row+col]-y.a[row+col])<.01f))return false;
                        bound+=32.f*residual(row+col);
                    }
                    if(!(bound<.05f))return false;
                }
            }
        }
        return true;
    }
    template<class Pose,class Body>
    static float residual(const ActionTrack& t,const ActionBook& book,const Body& b,
                          const Pose& now,const Pose& prev,const U* used){
        U n=0,accepted=0;
        float sum=0;
        for(U j=0;j<b.parts;++j){
            const auto& p=now.parts[b.first+j];
            if(!p.shape.vertices){
                // A rigid accessory with a known UV stream, such as a
                // creature's ranged weapon, can rule out a shared body.
                if(p.mount.id==~0u&&p.count>=48&&!book.attachment(p.count,U(p.key)))return invalid;
                continue;
            }
            if(!used[j]||p.start>now.samples.size()||p.count>now.samples.size()-p.start||
                used[j]-1>prev.samples.size()||p.count>prev.samples.size()-(used[j]-1))return invalid;
            auto* shape=book.shape(p.shape);
            auto* slots=shape?book.geometry.slots(*shape,p.count):nullptr;
            const auto* old=prev.samples.data()+used[j]-1;
            const auto* current=now.samples.data()+p.start;
            for(U i=0;i<p.count;i+=std::max(1u,p.count/48)){
                ++n;
                if(!slots)continue;
                auto v=slots[i];
                float best=invalid;
                for(U slot:{U(v&255),U(v>>8)})if(slot&&slot<=t.width){
                    auto d=old[i].place-t.measured[slot-1](current[i].place);
                    best=std::min(best,d.length2());
                }
                if(best<t.tolerance*t.tolerance){++accepted;sum+=best;}
            }
        }
        if(!accepted||accepted*10<n*9)return invalid;
        return sum/accepted+float(n-accepted)*.01f/n;
    }
    template<class Pose,class Body>
    static bool agree(const ActionTrack& t,const ActionTrack& q,const Body& b,const Pose& now){
        auto& lhs=b.book->variant(t.variant);
        auto& rhs=b.book->variant(q.variant);
        ActionBook::Mask mask;
        for(U j=0;j<b.parts;++j){
            auto& p=now.parts[b.first+j];
            if(!p.shape.vertices){
                if(p.mount.id==~0u)return false;
                continue;
            }
            auto* l=lhs.shape(p.shape);
            auto* r=rhs.shape(p.shape);
            if(!l||!r)return false;
            auto* a=lhs.geometry.slots(*l,p.count);
            auto* c=rhs.geometry.slots(*r,p.count);
            if(!a||!c||std::memcmp(a,c,sizeof(*a)*p.count))return false;
            for(U k=0;k<p.count;k++){
                U x=a[k]&255,y=a[k]>>8;
                if(x>ActionBook::limit||y>ActionBook::limit||
                   !(now.samples[p.start+k].place.length2()<=32.f*32.f))return false;
                if(x)mask[x-1]=true;
                if(y)mask[y-1]=true;
            }
        }
        if(equivalent(t,q,mask))return true;
        // Wide-angle joints can overrun the coarse box bound while the
        // two motions coincide at every vertex actually on screen.
        if(!mask.any()||t.count!=q.count)return false;
        float difference=0,movement=0;
        U checked=0;
        bool sameTiming=lhs.actions[t.path.from.track].code==rhs.actions[q.path.from.track].code&&
                        std::abs(t.path.from.phase-q.path.from.phase)<.01f&&std::abs(t.path.to.phase-q.path.to.phase)<.01f;
        for(U j=0;j<b.parts;++j){
            auto& p=now.parts[b.first+j];
            if(!p.shape.vertices)continue;
            auto* slots=lhs.geometry.slots(*lhs.shape(p.shape),p.count);
            for(U k=0;k<p.count;k++)for(U joint:{U(slots[k]&255),U(slots[k]>>8)}){
                if(!joint)continue;
                if(joint>t.width||joint>q.width)return false;
                U r=joint-1;
                Vec v=now.samples[p.start+k].place;
                Vec d=t.endpoint()[r](v)-q.endpoint()[r](v);
                for(U h=1;h+1<t.count;h++){
                    Vec p1=t.knots[h][r](v),p2=q.knots[h][r](v);
                    Vec delta=p1-p2-d*t.phase(h);
                    float e=delta.length2();
                    if(!(e<(sameTiming?.09f:.0025f)))return false;
                    difference+=e;
                    movement+=(p1-v).length2();
                    ++checked;
                }
            }
        }
        // The wider peak allowance is only for large, synchronized
        // movements that stay within the same average error budget.
        return checked&&difference<.0025f*checked&&
               difference<.0004f*checked+.0004f*movement;
    }
    // Use a floor witness only to separate an otherwise indistinguishable
    // pair. An unmeasured, airborne, or sloping support provides no hint.
    static int floorMatch(const ActionMatch::Path& path,bool both){
        if(!both)return 0;
        float z=std::max(std::abs(path.from.offset.z),std::abs(path.to.offset.z));
        return z<.025f?1:z>.20f?-1:0;
    }
    std::vector<ActionTrack> check;
    template<class Pose,class Body,class Map>
    bool select(ActionTrack& winner,const Body& a,const Body& b,const Pose& now,
                const Pose& prev,const U* used,U ms,float yaw,Map convert,U samples){
        const auto& group=*b.book;
        if(group.alternatives.size()>=Skin::Sources{}.size())return false;
        if(check.empty())check.resize(1);
        auto& other=check.front();
        float best=invalid;
        bool tie=false;
        int witness=0;
        const bool floor=a.floorMeasured&&b.floorMeasured;
        for(U i=0;i<=group.alternatives.size();i++){
            auto& start=a.matches(i);auto& end=b.matches(i);
            if(!start.used||!end.used)continue;
            auto& src=group.variant(i);
            ActionTrack& candidate=best==invalid?winner:other;
            candidate.variant=i;
            if(!candidate.begin(src,start,end,ms,yaw,convert,samples))continue;
            float e=candidate.path.from.error+candidate.path.to.error;
            if(e>.01f)continue;
            float score=e+residual(candidate,src,b,now,prev,used);
            if(!(score<invalid))continue;
            float tol=.00005f+std::min(score,best)*.10f;
            int support=floorMatch(candidate.path,floor);
            bool level=std::abs(score-best)<=tol;
            if(score<best-tol||(level&&support>0&&witness<0&&!tie)){
                if(&candidate!=&winner){
                    // Re-evaluate only a better choice. Avoid copying all
                    // 14 rows of a partially initialized transform table.
                    winner.variant=i;
                    if(!winner.begin(src,start,end,ms,yaw,convert,samples))return false;
                }
                best=score;witness=support;tie=false;
            }else if(level&&!(support<0&&witness>0)){
                if(!agree(winner,candidate,b,now))tie=true;
                if(support!=witness)witness=0;
            }
        }
        return best<invalid&&!tie;
    }
};
} // namespace world3d
