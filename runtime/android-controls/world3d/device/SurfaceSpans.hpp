#pragma once
#include "InstanceRuns.hpp"

namespace world3d {
// The fast programs assume the original lighting, no texture overlay,
// no per-draw tint and fixed opacity rules. A mask is not an opaque
// surface: it still samples the texture alpha at the submitted threshold.
enum PassChoice : Byte { generalPass, solidPass, leafPass };

struct SurfaceSpans {
    static PassChoice choose(const Mesh& m,bool opaque,bool lit,bool solid,bool leaves){
        if(m.source||m.fvf!=0x112||secondary(m)||lit)return generalPass;
        U flags=m.flags&~(BackCull|FrontCull|ClampX|ClampY);
        if(!flags&&opaque&&solid)return solidPass;
        if((flags==Alpha||flags==(Alpha|NoDepth))&&m.ref==128&&leaves)return leafPass;
        return generalPass;
    }

    // Only switch programs for uninterrupted spans. Do not tag skipped
    // pieces as eligible even if they happen to lie inside a span.
    template<class Classify>
    static U assign(std::vector<Byte>& out,const Plan& plan,const InstanceRuns& runs,
                       const std::vector<Byte>& replaced,U count,Classify classify){
        out.assign(count,0);
        U start=0,instances=0,draws=0;
        PassChoice active=generalPass;
        for(U j=0;j<=count;++j){
            PassChoice type=generalPass;
            if(j<count){
                const auto& p=plan.items[j];
                if(!p.visible||replaced[j]||!runs.size[j])continue;
                // Actors and cover use the general program but still cost a draw.
                ++draws;
                if(p.actor||p.cover)continue;
                type=classify(j);
            }
            if(type!=active){
                if(instances&&instances<4)std::fill(out.begin()+start,out.begin()+j,Byte(0));
                active=type;
                instances=0;
                start=j;
            }
            if(type!=generalPass){
                instances+=runs.size[j];
                out[j]=Byte(type);
            }
        }
        return draws;
    }
};
}
