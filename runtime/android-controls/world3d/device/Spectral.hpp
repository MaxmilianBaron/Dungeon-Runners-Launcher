#pragma once
#include "Figure.hpp"
#include "StrideArc.hpp"

namespace world3d {
// A translucent character sometimes draws its rigid attachments in the
// same additive pass. Keep other blended scenery, loot and particles in
// the world. The ordinary silhouette gate must have found a unique owner.
struct Spectral {
    struct Witness {
        U group,blend,tint,flags;
        U pieces=0;
        std::array<Vec,8> hands{};
        U count=0;
        bool same(const Mesh& m) const{
            return m.flags==flags&&m.tint==tint&&m.blend==blend;
        }
        void note(const Joint::Point& joint){
            if(joint.id!=LegRig::code("Bip01 L Hand")&&joint.id!=LegRig::code("Bip01 R Hand"))return;
            for(U k=0;k<count;k++)if((hands[k]-joint.pos).length2()<.0001f)return;
            if(count<hands.size())hands[count++]=joint.pos;
        }
    };
    std::vector<Witness> pass;
    static bool additive(const Mesh& m){
        constexpr U required=Blend|Add|NoDepth;
        return m.fvf==0x112&&(m.flags&required)==required&&!(m.flags&(Multiply|Shadow|Screen));
    }
    void begin(const SkinIndex& skins,const Byte* src,const Mesh* meshes,
               const std::vector<Piece>& pieces,MeshPool arena){
        pass.clear();
        for(size_t j=0;j<pieces.size();++j){
            auto& m=meshes[j];auto& p=pieces[j];
            if(m.source!=2||!additive(m)||!p.actor||!p.skin.skeleton()||!p.visible)continue;
            auto same=[&](const Witness& v){return v.group==p.group&&v.same(m);};
            auto at=std::find_if(pass.begin(),pass.end(),same);
            if(at==pass.end()){
                if(pass.size()>=64)continue;
                pass.push_back({p.group,m.blend,m.tint,m.flags});
                at=pass.end()-1;
            }
            ++at->pieces;
            Joint::Point points[Joint::limit];
            U n=skins.sample(p.skin,arena.at(src,m),m,points);
            for(U i=0;i<n;++i)at->note(points[i]);
        }
    }
    bool accepts(U group,const Mesh& m)const{
        if(m.source||!additive(m))return false;
        Vec origin=point(m.model,{});
        float best=1.e10f,next=best;
        for(const auto& v:pass){
            if(!v.same(m)||v.pieces<2)continue;
            float& distance=v.group==group?best:next;
            for(U i=0;i<v.count;++i)
                distance=std::min(distance,(v.hands[i]-origin).length2());
        }
        return best<2.8f*2.8f&&next>best*1.35f+.16f;
    }
};
}
