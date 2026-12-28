#pragma once
#include "Plan.hpp"

namespace world3d {

// Frame-local labels only. The client supplies geometry, not persistent
// entity ids. Use world coordinates so camera motion never enters a track.
struct Track {
    Vec anchor{},clip{};
    U identity=0,group=0;
    Vec step{};
    bool follow=false;
    Vec velocity{};
    float span=0;
    U history=0;
    bool planted=false,together=false;
    void observe(const Track& old,float ms){
        if(!planted||!old.planted||ms<12.f||ms>360.f||follow!=old.follow)return;
        Vec d=anchor-old.anchor;
#ifdef MOBILE_TRACK
        const auto v=MOBILE_TRACK(d.x,d.y,d.z,ms,{old.velocity.x,old.velocity.y,old.history});
        if(!v.history)return;
        velocity={v.x,v.y,0.f};span=ms;history=v.history;
#else
        float range=d.x*d.x+d.y*d.y;
        if(!(range>=0.f&&range<=ms*ms*.14f*.14f&&std::abs(d.z)<.65f*std::sqrt(range)+2.5f))return;
        d.z=0;
        velocity=range<1.6f*1.6f?Vec{}:d*(1.f/ms);
        span=ms;
        history=1;
        if(!old.history)return;
        // A stop or turn must not drag the model along its former path.
        float a=velocity.length2(),b=old.velocity.length2();
        float dot=velocity.x*old.velocity.x+velocity.y*old.velocity.y;
        if(a==0&&b==0)history=2;
        if(a>.000025f&&b>.000025f&&std::max(a,b)<4.f*std::min(a,b)&&dot>.84f*std::sqrt(a*b)){
            velocity=velocity*.78f+old.velocity*.22f;
            history=std::min(5u,old.history+1);
        }
#endif
    }
    Vec advance(float ms)const{
        if(history<2||ms>310.f||ms>span*1.8f||ms<span*.46f)return {};
        return velocity*ms;
    }
};

struct Correspondence {
    static constexpr U limit=192, none=~U(0);
    struct Choice {
        float first=1.e10f,second=1.e10f;
        U index=none;
        void offer(U other,float cost){
            if(cost<first){second=first;first=cost;index=other;}
            else if(cost<second)second=cost;
        }
        bool sure()const{return index!=none&&second>=first*1.35f+.5f;}
    };
    struct Pair {U to,from;float cost;};
    std::vector<Pair> nearby;
    std::array<Choice,limit> forward{},back{};
    std::array<U,limit> direct{};
    std::array<bool,limit> claimed{},candidate{};
    U guarded=0,resolved=0,changed=0,total=0;
    void clear(){guarded=resolved=changed=total=0;}
    bool certain(U to)const{
        const Choice& c=forward[to];
        return c.sure()&&back[c.index].index==to&&back[c.index].sure();
    }
    void assign(const Plan& plan,const std::vector<Track>& old,float ms,std::vector<U>& result){
        clear();
        const auto& g=plan.figures;
        result.assign(g.size(),none);
        if(old.empty()||g.size()>limit||old.size()>limit)return;
        auto reset=[&]{
            std::fill_n(forward.begin(),g.size(),Choice{});
            std::fill_n(back.begin(),old.size(),Choice{});
        };
        reset();
        std::fill_n(claimed.begin(),old.size(),false);
        std::fill_n(candidate.begin(),g.size(),false);
        nearby.clear();
        // Keep the original teleport gate: no velocity can extend it.
        const float reach=std::min(55.f,3.5f+.155f*ms);
        // Index only eligible figures. Preserve original tie order, including
        // the alternate identity when a player changes animation mid-step.
        std::array<U,256> heads;
        std::array<U,2*limit> links;
        heads.fill(none);
        auto bucket=[](U key){return (key*2654435761u)>>24;};
        for(U i=U(g.size());i-- > 0;){
            const auto& b=g[i];
            if(b.shared||!b.rect.valid())continue;
            auto insert=[&](U slot,U key){links[slot]=heads[key];heads[key]=slot;};
            const U key=bucket(b.identity);
            insert(i,key);
            if(b.follow&&b.linkSpan&&float(b.linkSpan)==ms&&bucket(b.linkFrom)!=key)
                insert(i+limit,bucket(b.linkFrom));
        }
        for(U j=0;j<old.size();++j){
            const auto& a=old[j];
            Vec shift=a.advance(ms);
            float run=shift.length2();
            for(U slot=heads[bucket(a.identity)];slot!=none;slot=links[slot]){
                const U i=slot<limit?slot:slot-limit;
                const auto& b=g[i];
                const bool step=b.follow&&b.linkSpan&&float(b.linkSpan)==ms&&b.linkFrom==a.identity;
                if(b.priorSlot!=SpawnFocus::none&&(!step||!a.together||a.group!=b.priorSlot))continue;
                if(b.follow!=a.follow&&!(step&&a.together&&b.priorSlot==a.group))continue;
                if(b.identity!=a.identity&&!step)continue;
                Vec d=b.anchor-a.anchor;
                float distance=d.length2();
                if(!(distance<reach*reach)&&!(step&&distance<ViewStep::limit*ViewStep::limit))continue;
                candidate[i]=true;
                forward[i].offer(j,distance);
                back[j].offer(i,distance);
                float cost=distance;
                if(run>1.f&&a.planted&&b.supported){
                    float residual=(d-shift).length2();
                    // A wall or a turn is more likely than a long excursion
                    // in the opposite direction. A close match to the
                    // last measured speed can resolve a crossing. Never
                    // extrapolate the displayed coordinates themselves.
                    float stopped=distance+run*.25f;
                    cost=std::min(stopped,residual*.95f+distance*.05f);
                }
                nearby.push_back({i,j,cost});
            }
        }
        for(U i=0;i<g.size();++i)direct[i]=certain(i)?forward[i].index:none;
        // Resolve mutually unique pairs, then reconsider short unclaimed
        // tracks next to a confirmed stationary neighbour. Never force a
        // last pair just because the counts on both sides happen to match.
        for(int pass=0;pass<3;++pass){
            reset();
            for(auto& p:nearby){
                if(result[p.to]!=none||claimed[p.from])continue;
                forward[p.to].offer(p.from,p.cost);
                back[p.from].offer(p.to,p.cost);
            }
            U before=total;
            for(U i=0;i<g.size();++i)if(certain(i)){
                const U j=forward[i].index;
                if(pass&&(forward[i].first>6.25f||(direct[i]!=none&&direct[i]!=j)))continue;
                result[i]=j;
                claimed[j]=true;
                ++total;
                if(direct[i]==none)++resolved;
                else if(direct[i]!=j)++changed;
            }
            if(total==before)break;
        }
        for(U i=0;i<g.size();++i)if(candidate[i]&&result[i]==none)++guarded;
    }
};
} // namespace world3d
