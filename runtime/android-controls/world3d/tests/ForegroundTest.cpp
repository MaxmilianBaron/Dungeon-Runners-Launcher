#include "../device/Foreground.hpp"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <random>
using namespace world3d;
int main(){
    Foreground clip;
    Mesh mesh{};mesh.vertices=360;mesh.fvf=0x112;mesh.triangles=mesh.vertices/3;
    auto& a=mesh.model.a;a[0]=a[5]=a[10]=a[15]=1.f;
    std::vector<Byte> pool(mesh.vertices*stride(mesh.fvf)+mesh.triangles*6);
    auto place=[&](U i,Vec p){
        auto id=uint16_t(i);
        std::memcpy(&pool[i*stride(mesh.fvf)],&p,sizeof(p));
        std::memcpy(&pool[mesh.vertices*stride(mesh.fvf)+2*i],&id,sizeof(id));
    };
    Vec cam{0,0,10},hero{0,50,5};
    for(U i=0;i<mesh.vertices;i++)place(i,{0,0,10});
    assert(clip.reduce(mesh,pool.data(),cam,hero)&&clip.keep.empty());
    // Keep triangles with one vertex across either visibility plane.
    place(2,{0,0,1.999f});place(3,{0,7,10});place(6,{0,5.975f,10});
    assert(clip.reduce(mesh,pool.data(),cam,hero)&&clip.keep.size()==9);
    for(U i=0;i<9;i++)assert(clip.keep[i]==i);
    mesh.source=3;assert(!clip.reduce(mesh,pool.data(),cam,hero));mesh.source=0;
    a[13]=200;assert(!clip.reduce(mesh,pool.data(),cam,hero));
    std::mt19937 engine(2458);
    std::uniform_real_distribution<float> d(-10,10);
    int reductions=0;
    for(int t=0;t<2300;t++){
        a[12]=d(engine);a[13]=d(engine);a[14]=d(engine);
        std::vector<Vec> points;
        for(U i=0;i<mesh.vertices;i++){
            Vec p{d(engine),d(engine),d(engine)+9};
            place(i,p);points.push_back(point(mesh.model,p));
        }
        if(!clip.reduce(mesh,pool.data(),cam,hero))continue;
        size_t at=0;
        for(U j=0;j<mesh.vertices;j+=3){
            if(at<clip.keep.size()&&clip.keep[at]==j){
                assert(clip.keep[at+1]==j+1&&clip.keep[at+2]==j+2);at+=3;
            }else{
                ++reductions;
                for(int k=0;k<4;k++){
                    Vec v=k<3?points[j+k]:(points[j]+points[j+1]+points[j+2])*(1.f/3);
                    auto r=v-cam;
                    assert(v.z-hero.z> -3.f&&(50*r.y-5*r.z)/2525.f<.12f);
                }
            }
        }
        assert(at==clip.keep.size());
    }
    assert(reductions>1000);
    printf("Foreground: %d invisible triangles rejected, crossing triangles retain order\n",reductions);
}
