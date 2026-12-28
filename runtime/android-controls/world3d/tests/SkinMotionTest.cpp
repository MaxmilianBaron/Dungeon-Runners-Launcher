#include "../device/SkinMotion.hpp"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <limits>
using namespace world3d;
int main(){
    struct Lane{U bone;float influence;};
    const Lane weights[]={{9,.1f},{2,.225f},{2,.225f},{5,.45f}};
    int order[]={0,1,2,3};
    do{
        SkinMotion motion;
        for(int i:order)assert(motion.add(weights[i].bone,weights[i].influence));
        assert(motion.joint()==5);
    }while(std::next_permutation(order,order+4));
    for(U first:{2,5}){
        SkinMotion motion;
        assert(motion.add(first,.5f)&&motion.add(7-first,.5f));
        assert(motion.joint()==2);
    }
    SkinMotion motion;
    assert(motion.joint()==~U(0));
    assert(!motion.add(0,-.1f));
    assert(!motion.add(0,1.3f));
    assert(!motion.add(0,std::numeric_limits<float>::quiet_NaN()));
    assert(motion.add(3,.9f)&&motion.joint()==~U(0));
    assert(motion.add(7,.1f)&&motion.joint()==3);
    static_assert(SkinMotion::eventBytes(1)==28);
    static_assert(SkinMotion::eventBytes(5)==13);
    static_assert(SkinMotion::eventBytes(43)==13);
    std::puts("SkinMotion: duplicate weights, ties, legacy event tables and missing joints");
}
