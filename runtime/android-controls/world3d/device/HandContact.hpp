#pragma once
#include "Figure.hpp"
#include "StrideArc.hpp"

namespace world3d {
// The pivot on a crossbow or staff can be several units from the grip.
// Resolve overlapping candidates with a vertex actually next to a wrist.
// Unrelated, hidden, weak or conflicting observations are inconclusive.
struct HandContact {
    static constexpr U limit=64;
    static constexpr U ids[2]={LegRig::code("Bip01 L Hand"),LegRig::code("Bip01 R Hand")};
    struct Pair {
        Vec wrist[2]{};
        U seen=0,ambiguous=0;
        void note(U j,Vec p){
            U flag=1u<<j;
            if((seen&flag)&&(wrist[j]-p).length2()>.09f)ambiguous|=flag;
            wrist[j]=p;
            seen|=flag;
        }
    };
    std::vector<Pair> hands;
    U budget=0;
    void begin(const SkinIndex& skins,const Byte* src,const Mesh* meshes,
               const std::vector<Piece>& pieces,MeshPool arena,size_t groups){
        hands.clear();budget=0;
        if(groups<2||groups>limit||!src)return;
        hands.resize(groups);
        for(size_t j=0;j<pieces.size();++j){
            auto& m=meshes[j];auto& p=pieces[j];
            if(!p.actor||!p.skin.human()||p.group>=groups||!p.visible||m.source!=2||m.fvf!=0x112)continue;
            U first=p.skin.first,n=p.skin.count;
            if(first>skins.joints.size()||n>Joint::limit||n>skins.joints.size()-first)continue;
            for(U k=0;k<n;++k){
                auto& pin=skins.joints[first+k];
                if(pin.id!=ids[0]&&pin.id!=ids[1])continue;
                Joint::Point point;
                if(pin.sample(arena.at(src,m),m,point))hands[p.group].note(pin.id==ids[1],point.pos);
            }
        }
        budget=65536;
    }
    static constexpr float unavailable=1.e10f;
    struct Test {
        float closest=unavailable,other=unavailable;
        int index=-1;
        bool incomplete=false;
        void measure(HandContact& context,U group,const Mesh& m,const Byte* bytes,Vec pivot){
            if(!bytes||group>=context.hands.size()||m.fvf!=0x112||!m.vertices)return;
            auto& h=context.hands[group];
            float score=unavailable;
            for(U k=0;k<2;k++){
                if(!(h.seen&~h.ambiguous&(1u<<k)))continue;
                Vec wrist=h.wrist[k];
                float mount=(wrist-pivot).length2();
                if(!(mount<=3.5f*3.5f))continue;
                if(m.vertices>context.budget){incomplete=true;return;}
                context.budget-=m.vertices;
                float contact=unavailable;
                for(U j=0;j<m.vertices;j++){
                    Vec v;
                    std::memcpy(&v,bytes+32*j,12);
                    contact=std::min(contact,(point(m.model,v)-wrist).length2());
                }
                if(contact<1.6f*1.6f)score=std::min(score,contact+.025f*mount);
            }
            if(score<closest){other=closest;closest=score;index=int(group);}
            else other=std::min(other,score);
        }
        int owner(int fallback)const{
            if(incomplete||index<0)return fallback;
            return other>closest*1.35f+.16f?index:-1;
        }
    };
};
} // namespace world3d
