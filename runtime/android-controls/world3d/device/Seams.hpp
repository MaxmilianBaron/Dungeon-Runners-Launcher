#pragma once
#include "Figure.hpp"

namespace world3d {
// For two nearby skeletons of the same family, clothing centroids are
// unreliable. A hand or boot can be closer to the other player. Sample
// the actual meeting edges of the skinned pieces for just those pairs.
// No persistent model identifiers or previous pose assumptions are needed.
struct Seams {
    static constexpr U maxRoots=48,maxPoints=12288,buckets=8192;
    static constexpr float reach=.085f;
    struct Knot { Vec pos; U group,next; };
    struct Vote {
        float total=0,best=0;
        U index=0,hits=0;
        void offer(U vertex,float distance){
            if(distance>=reach*reach)return;
            if(index!=vertex){index=vertex;best=0;++hits;}
            float weight=distance<.000004f?3000.f:1.f/(.0036f+distance);
            if(weight>best){total+=weight-best;best=weight;}
        }
    };
    struct Pin {Joint::Point point;U group;};
    struct Source { U group,identity;Vec center; };
    std::vector<Source> sources;
    std::vector<Pin> pins;
    std::vector<Knot> knots;
    std::vector<U> heads;
    uint64_t active=0;
    U probes=0;
    static U bucket(int x,int y,int z){
        return ((U(x)*73856093u)^(U(y)*19349663u)^(U(z)*83492791u))&(buckets-1);
    }
    static bool valid(Vec v){
        return std::abs(v.x)<1e7f&&std::abs(v.y)<1e7f&&std::abs(v.z)<1e7f;
    }
    static int cell(float x){return int(std::floor(x*(.5f/reach)));}
    static Vec spot(const Mesh& m,const Byte* src,U index){
        Vec local;
        std::memcpy(&local,src+index*32,12);
        return point(m.model,local);
    }
    bool near(U i)const{return i<maxRoots&&(active&(uint64_t(1)<<i))!=0;}
    void begin(const std::vector<Figure>& figures){
        active=0;knots.clear();pins.clear();sources.clear();probes=0;
        if(figures.size()<2||figures.size()>maxRoots)return;
        for(U i=0;i<figures.size();++i){
            auto& g=figures[i];
            if(!g.skin.skeleton()||g.core<3)continue;
            for(U j=0;j<i;++j){
                auto& b=figures[j];
                if(b.core!=g.core||g.skin.conflicts(b.skin))continue;
                Vec d=g.pivot-b.pivot;
                if(d.x*d.x+d.y*d.y<=12.f*12.f&&std::abs(d.z)<=7.f)
                    active|=(uint64_t(1)<<i)|(uint64_t(1)<<j);
            }
        }
        if(active){heads.assign(buckets,0);probes=300000;}
    }
    void add(const SkinIndex& skins,const Piece& part,const Mesh& m,const Byte* data){
        U group=part.group;
        if(!near(group)||m.fvf!=0x112)return;
        Vec middle=part.bounds.center();
        for(const auto& earlier:sources)if(group==earlier.group&&earlier.identity==m.identity&&
            (middle-earlier.center).length2()<.000001f)return;
        if(sources.size()>=maxRoots*4){active=0;return;}
        sources.push_back({group,m.identity,middle});
        Joint::Point points[Joint::limit];
        U slots=skins.sample(part.skin,data,m,points);
        for(U j=0;j<slots&&pins.size()<768;++j)pins.push_back({points[j],group});
        if(m.vertices>maxPoints-knots.size()){active=0;return;}
        for(U j=0;j<m.vertices;++j){
            Vec p=spot(m,data,j);
            if(!valid(p))continue;
            U& head=heads[bucket(cell(p.x+reach),cell(p.y+reach),cell(p.z+reach))];
            knots.push_back({p,group,head});
            head=U(knots.size());
        }
    }
    int match(const SkinIndex& skins,const Skin& part,const Mesh& m,const Byte* data,
              const std::vector<Figure>& figures)const{
        Joint::Point points[Joint::limit];
        U slots=skins.sample(part,data,m,points);
        if(!slots||pins.empty())return -1;
        std::array<float,maxRoots> score{};
        for(U i=0;i<slots;++i){
            std::array<float,maxRoots> nearest{};
            for(const auto& p:pins){
                if(p.point.id!=points[i].id||part.conflicts(figures[p.group].skin))continue;
                float distance=(p.point.pos-points[i].pos).length2();
                if(distance<.15f*.15f)
                    nearest[p.group]=std::max(nearest[p.group],1.f/(distance+.00025f));
            }
            for(U k=0;k<maxRoots;++k)score[k]+=nearest[k];
        }
        int result=-1;
        float best=0,next=0;
        for(U k=0;k<maxRoots;++k){
            if(score[k]>best){next=best;best=score[k];result=int(k);}
            else next=std::max(score[k],next);
        }
        return best>next*1.35f?result:-1;
    }
    int owner(const SkinIndex& skins,const Piece& item,const Mesh& m,const Byte* data,
              int fallback,const std::vector<Figure>& figures){
        if(!active||!item.skin.skeleton()||fallback<0||!near(U(fallback))||m.fvf!=0x112)return fallback;
        int matched=match(skins,item.skin,m,data,figures);
        if(matched>=0)return matched;
        // A vertex can vote at most once per body, irrespective of how
        // many duplicate shadow passes or coincident edges were submitted.
        std::array<Vote,maxRoots> votes{};
        for(U j=0;j<m.vertices;++j){
            if(probes<8){active=0;return fallback;}
            probes-=8;
            Vec p=spot(m,data,j);
            if(!valid(p))continue;
            int x=cell(p.x),y=cell(p.y),z=cell(p.z);
            for(int bit=0;bit<8;++bit){
                U n=heads[bucket(x+(bit&1),y+((bit>>1)&1),z+(bit>>2))];
                while(n){
                    if(!probes){active=0;return fallback;}
                    --probes;
                    const Knot& k=knots[n-1];
                    votes[k.group].offer(j+1,(p-k.pos).length2());
                    n=k.next;
                }
            }
        }
        int result=fallback;
        float best=0,next=0;
        for(U k=0;k<maxRoots&&k<figures.size();++k){
            const auto& v=votes[k];
            if(v.hits<3||item.skin.conflicts(figures[k].skin)||!near(k))continue;
            if(v.total>best){next=best;best=v.total;result=int(k);}
            else next=std::max(next,v.total);
        }
        return best>next*1.12f?result:fallback;
    }
};
}
