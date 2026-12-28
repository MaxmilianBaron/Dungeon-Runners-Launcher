#pragma once
#include "Stream.hpp"
#include <algorithm>
#include <array>
#include <bitset>
#include <cmath>
#include <vector>

namespace world3d {
// A generated room is identified only from the structural geometry in the
// current picture. The client never recreates a maze, reads a seed or infers
// the contents of another cell. Several templates may share the same floor.
struct RoomEvidence {
    static constexpr U limit=128, bucketCount=2048, maximum=16384;
    using Mask=std::bitset<limit>;
    struct Sample {
        Matrix model;
        U surface,next;
        Mask templates,definite;
    };
    struct Cell {
        int x=0,y=0;
        Mask candidates;
        int firstX=0,firstY=0,secondX=0,secondY=0;
        bool started=false,baseline=false,confirmed=false;
        void note(int u,int v,const Mask& possible){
            if(possible.none())return;
            if(!started){
                started=true;firstX=u;firstY=v;candidates=possible;
                return;
            }
            candidates&=possible;
            // Do not count separate material passes at one origin, or a
            // single straight row of repeating floor stones, as a room.
            int dx=u-firstX,dy=v-firstY;
            if(!baseline){
                if(dx*dx+dy*dy>=64){baseline=true;secondX=dx;secondY=dy;}
            }else if(std::abs(secondX*dy-secondY*dx)>=64)confirmed=true;
        }
        bool complete()const{return confirmed&&candidates.any();}
        bool allows(Mask support)const{return complete()&&(support&candidates)==candidates;}
        bool operator==(const Cell& other)const{
            return x==other.x&&y==other.y&&candidates==other.candidates;
        }
    };
    struct Local {
        int x,y,ox,oy;
        U bucket;
    };
    std::vector<U> sources;
    std::array<U,bucketCount> first{};
    std::vector<Sample> samples;
    std::vector<Cell> current,previous;
    U active=0,revision=0;
    int span=0;
    bool failed=false;
    bool local(const Matrix& m,Local& result)const{
        float fx=m.a[12],fy=m.a[13];
        if(!span||!std::isfinite(fx)||!std::isfinite(fy)||std::abs(fx)>200000.f||std::abs(fy)>200000.f)return false;
        int x=int(std::round(fx)),y=int(std::round(fy));
        // A submesh pivot may be fractional. The grid only selects a bucket.
        // observe() verifies the full, unrounded transform and all vertices.
        // Avoid half-cell ties and ambiguous pieces on the room boundary.
        if(std::abs(fx-x)>.46f||std::abs(fy-y)>.46f)return false;
        int u=(x%span+span)%span,v=(y%span+span)%span;
        if(!u||!v)return false;
        result={u,v,x-u,y-v,(U(u)*223u+U(v)*103u+(U(v)>>3))&(bucketCount-1)};
        return true;
    }
    void attach(const Matrix& model,U surface,bool fixed=true){
        Local coord{};
        if(failed||!active||active>limit||!local(model,coord)||coord.ox||coord.oy)return;
        U& head=first[coord.bucket];
        for(U j=head;j;j=samples[j-1].next){
            auto& seen=samples[j-1];
            if(seen.surface!=surface||std::memcmp(seen.model.a,model.a,sizeof(model.a)))continue;
            seen.templates.set(active-1);
            if(fixed)seen.definite.set(active-1);
            return;
        }
        if(samples.size()>=maximum){failed=true;return;}
        Sample sample{model,surface,head,{},{}};
        if(fixed)sample.definite.set(active-1);
        sample.templates.set(active-1);
        samples.push_back(sample);
        head=U(samples.size());
    }
    static Matrix translate(Matrix m,int x,int y){
        m.a[12]+=float(x);
        m.a[13]+=float(y);
        return m;
    }
    template<class Check>
    void observe(const Matrix& m,Check check){
        Local position{};
        if(!local(m,position))return;
        Mask match;
        for(U j=first[position.bucket];j;j=samples[j-1].next){
            const auto& item=samples[j-1];
            if(check(translate(item.model,position.ox,position.oy),item.surface))match|=item.templates;
        }
        if(match.none())return;
        for(auto& c:current){
            if(c.x!=position.ox||c.y!=position.oy)continue;
            c.note(position.x,position.y,match);return;
        }
        if(current.size()>=16)return;
        Cell cell{};
        cell.x=position.ox;cell.y=position.oy;
        cell.note(position.x,position.y,match);
        current.push_back(cell);
    }
    bool select(){
        current.erase(std::remove_if(current.begin(),current.end(),[](auto& c){return !c.complete();}),current.end());
        std::sort(current.begin(),current.end(),[](const auto& a,const auto& b){
            return a.x==b.x?a.y<b.y:a.x<b.x;
        });
        bool changed=current!=previous;
        if(changed){previous.swap(current);++revision;}
        current.clear();
        return changed;
    }
};
}
