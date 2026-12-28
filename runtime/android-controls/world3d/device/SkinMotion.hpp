#pragma once
#include "Stream.hpp"

namespace world3d {
// Determine which joint follows a vertex in the displayed pose. The client
// compares individual entries; duplicate weights do not form a larger one.
// Rigs inferred here must also pass the measured triangle in Joint::sample.
struct SkinMotion {
    U id=~U(0);
    float mass=0,best=0;
    bool add(U slot,float weight){
        if(!(weight>=0.f&&weight<=1.00001f))return false;
        mass+=weight;
        if(weight>best||(weight==best&&slot<id)){
            id=slot;
            best=weight;
        }
        return true;
    }
    U joint()const{return std::abs(mass-1.f)<.0001f?id:~U(0);}
    static constexpr U eventBytes(Byte controller){return controller==1?28u:13u;}
};
}
