#pragma once
#include "Figure.hpp"

namespace world3d {
// The arrival point can contain several players. While they share that
// point a centred silhouette is enough to locate the floor, but it does not
// identify the owner's character. Keep the possible origins for one frame.
// On the first camera translation, only a unique matching outfit with the
// same observed displacement can disambiguate them.
struct SpawnFocus {
    struct Origin {
        U slot,identity;
        Vec anchor;
        Outfit outfit;
        Skin::Family family;
    };
    static constexpr U limit=12,none=~U(0);
    std::array<Origin,limit> choices{};
    U count=0;
    static bool near(Vec p,Vec q){
        Vec d=p-q;
        return d.x*d.x+d.y*d.y<=1.5f*1.5f&&std::abs(d.z)<=2.1f;
    }
    void remember(std::vector<Figure>& figures,const Figure& focus){
        count=0;
        if(!focus.skin.human()||focus.core!=3)return;
        for(U j=0;j<figures.size();++j){
            Figure& g=figures[j];
            if(!g.skin.human()||g.core!=3||!near(focus.anchor,g.anchor)||
               g.body.size().z<9.f||g.body.size().z>=36.f)continue;
            if(count==limit){count=0;return;}
            choices[count++]={j,g.identity,g.anchor,g.outfit,g.skin.family};
        }
        if(count<2){count=0;return;}
        for(U j=0;j<count;++j)figures[choices[j].slot].together=true;
    }
    const Origin* unique(const Figure& g)const{
        if(!g.skin.human()||g.core!=3)return nullptr;
        const Origin* source=nullptr;
        for(U j=0;j<count;++j){
            const auto& c=choices[j];
            if(c.family!=g.skin.family||c.identity!=g.identity||!c.outfit.agrees(g.outfit))continue;
            if(source)return nullptr;
            source=&c;
        }
        return source;
    }
};
}
