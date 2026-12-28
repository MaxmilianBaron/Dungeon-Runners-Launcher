#pragma once
#include "Vector.hpp"
#include <algorithm>
#include <vector>

namespace world3d {
// Three non-collinear vertices assigned to one bone define its moving
// coordinate frame. Store the joint as coefficients in that frame. This
// also works for pieces which have a deliberate gap at the attachment.
struct Joint {
    static constexpr U limit=16;
    struct Vertex {Vec p;U bone;};
    struct Point {U id;Vec pos;};
    U id=0,i=0,j=0,k=0;
    float x=0,y=0,z=0;
    float side=0,base=0,third=0;

    static float dot(Vec a,Vec b){return a.x*b.x+a.y*b.y+a.z*b.z;}
    static Vec cross(Vec a,Vec b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
    static bool valid(Vec v){return v.length2()<1.e8f;}
    // Follow the widest triangle to avoid amplifying subpixel input noise.
    bool fit(U code,Vec pivot,const Vertex* vertex,const U* index,U count){
        if(!code||count<3||!valid(pivot))return false;
        id=code;i=index[0];
        auto furthest=[&](U a,U b, bool area){
            U best=a;
            float length=0;
            auto p=vertex[a].p;
            for(U n=0;n<count;++n){
                Vec line=vertex[index[n]].p-p;
                float d=area?cross(line,vertex[b].p-p).length2():line.length2();
                if(d>length){best=index[n];length=d;}
            }
            return best;
        };
        i=furthest(i,i,false);
        j=furthest(i,i,false);
        k=furthest(i,j,true);
        Vec a=vertex[i].p,u=vertex[j].p-a,v=vertex[k].p-a;
        if(!valid(a)||!valid(u)||!valid(v))return false;
        Vec d=pivot-a,w=cross(u,v);
        side=u.length2();base=v.length2();third=(u-v).length2();
        float denom=w.length2();
        if(!(side>.0001f&&denom>.0001f*side))return false;
        x=dot(cross(d,v),w)/denom;
        y=dot(cross(u,d),w)/denom;
        z=dot(d,w)/denom;
        return std::abs(x)+std::abs(y)+std::abs(z)<1000.f;
    }
    bool sample(const Byte* data,const Mesh& m,Point& result)const{
        if(!id||m.fvf!=0x112||std::max({i,j,k})>=m.vertices)return false;
        auto get=[&](U n){Vec v;std::memcpy(&v,data+32*n,sizeof(v));return v;};
        Vec pivot;
        if(!locate(get,pivot))return false;
        result={id,point(m.model,pivot)};
        return result.pos.length2()<1.e14f;
    }
    template<class Get> bool locate(Get get,Vec& pivot)const{
        Vec a=get(i),u=get(j)-a,v=get(k)-a;
        float scale=u.length2()/side;
        if(!(scale>.01f&&scale<100.f&&std::abs(v.length2()-base*scale)<.012f*scale*base&&
             std::abs((u-v).length2()-third*scale)<.012f*scale*third))return false;
        pivot=a+u*x+v*y+cross(u,v)*(z/std::sqrt(scale));
        return valid(pivot);
    }
};
}
