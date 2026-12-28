#pragma once
#include "ActionMatch.hpp"

namespace world3d {
// The graphics thread samples the action only between the two supplied
// observations. A table row maps one current joint to one earlier cel, in
// coordinates relative to the contact point. It also rotates the normal.
struct ActionTrack {
    using Book=ActionBook;
    using Bone=Book::Bone;
    using Quat=Book::Quat;
    static constexpr U steps=14;
    struct Transform {
        float a[12];
        void set(Quat q,Vec offset,float scale){
            Vec x=q.rotate({scale,0,0}),y=q.rotate({0,scale,0}),z=q.rotate({0,0,scale});
            *this={{x.x,y.x,z.x,offset.x,x.y,y.y,z.y,offset.y,x.z,y.z,z.z,offset.z}};
        }
        Vec operator()(Vec v)const{
            return {v.x*a[0]+v.y*a[1]+v.z*a[2]+a[3],v.x*a[4]+v.y*a[5]+v.z*a[6]+a[7],
                    v.x*a[8]+v.y*a[9]+v.z*a[10]+a[11]};
        }
    };
    using Row=std::array<Transform,Book::limit>;
    using Atlas=std::array<Row,steps>;
    static_assert(sizeof(Atlas)==steps*Book::limit*12*sizeof(float));
    Atlas knots;
    // The projected pose is needed for placement, but a camera move must
    // not influence whether the two samples belong to the same weapon.
    Row measured;
    U variant=0;
    ActionMatch::Path path;
    Book::Mask joints;
    U width=0;
    U assigned=0,held=0;
    float tolerance=0;
    U count=steps;
    float phase(U i)const{return float(i)/(count-1);}
    const Row& endpoint()const{return knots[count-1];}
    static Quat yaw(float a){return {0,0,std::sin(.5f*a),std::cos(.5f*a)};}
    template<class Map> bool begin(const Book& book,const ActionMatch::List& a,const ActionMatch::List& b,U ms,
               float turn,Map convert,U samples=steps){
        if(samples<2||samples>steps)return false;
        count=samples;
        joints=book.joints;
        width=book.samples.width;
        if(width<5||width>Book::limit)return false;
        assigned=held=0;
        if(!path.select(book,a,b,ms))return false;
        const auto fromOrigin=convert(path.from.offset);
        if(!std::isfinite(turn)||!(fromOrigin.length2()<4096))return false;
        const auto& x=path.from;
        const auto& y=path.to;
        const float delta=std::remainder(x.angle+turn-y.angle,6.28318530718f);
        if(std::abs(delta)>3.10f)return false;
        std::array<Bone,Book::limit> final;
        auto heading=yaw(y.angle),previous=yaw(x.angle);
        for(U j=0;j<width;j++){
            auto basis=path.local(book,j,0);
            final[j]={y.offset+heading.rotate(basis.at)*y.scale,heading*basis.q};
            knots[0][j].set({}, {},1);
            auto first=path.local(book,j,1);
            auto rotation=previous*first.q*final[j].q.inverse();
            auto center=x.offset+previous.rotate(first.at)*x.scale;
            measured[j].set(rotation,center-rotation.rotate(final[j].at)*(x.scale/y.scale),x.scale/y.scale);
        }
        for(U i=1;i<count;i++){
            float f=phase(i);
            float scale=y.scale+(x.scale-y.scale)*f;
            Vec offset=y.offset+(fromOrigin-y.offset)*f;
            auto facing=yaw(y.angle+delta*f);
            for(U j=0;j<width;j++){
                auto basis=path.local(book,j,f);
                auto rotation=facing*basis.q*final[j].q.inverse();
                auto center=offset+facing.rotate(basis.at)*scale;
                knots[i][j].set(rotation,center-rotation.rotate(final[j].at)*(scale/y.scale),scale/y.scale);
            }
        }
        tolerance=(.16f+2.f*(std::sqrt(x.error)+std::sqrt(y.error)))*y.scale;
        tolerance=std::min(tolerance,.65f*y.scale);
        return true;
    }
    // A pickup, effect or piece of a different loadout must not turn
    // into an attachment. Test the same transform against the entire draw.
    template<class P,class Q> U rigid(const P* data,const Q* old,U count)const{
        if(count<3)return 0;
        U winner=0;
        float limit=tolerance*tolerance;
        for(U k:{Book::Right,Book::Left,Book::Shield,Book::HandR,Book::HandL}){
            const auto& transform=measured[k];
            float peak=0;
            for(U i=0;i<count;i++){
                auto& v=data[i];
                float e=(old[i].place-transform(v.relative)).length2();
                if(!(e<limit)){peak=limit;break;}
                peak=std::max(peak,e);
            }
            if(peak<limit){winner=k+1;limit=peak;}
        }
        return winner;
    }
    // Keep an exact residual for both endpoints. No endpoint can move even
    // if the measured body has a slightly different scale or camera pitch.
    template<class P> bool bind(P& v,Vec original,U slot)const{
        U alt=slot>>8;
        slot&=255;
        if(!slot||slot>width||alt>width)return false;
        auto available=[&](U s){return s&&joints[s-1];};
        if(!available(alt))alt=0;
        if(!available(slot)){if(!alt)return false;slot=alt;alt=0;}
        Vec d=original-measured[slot-1](v.relative);
        if(alt){
            Vec other=original-measured[alt-1](v.relative);
            if(other.length2()<d.length2()){d=other;slot=alt;}
        }
        if(!(d.length2()<tolerance*tolerance))return false;
        Vec residual=v.source-endpoint()[slot-1](v.relative);
        if(!(residual.length2()<256.f))return false;
        v.bone=Byte(slot);v.residual=residual;
        return true;
    }
    template<class P> Vec point(const P& v,U i)const{
        return knots[i][v.bone-1](v.relative)+v.residual*phase(i);
    }
    // Any atlas capacity can be used. The result is a chord of two
    // bounded samples even when an actor has room for fewer than the requested cels.
    void resample(Row* out,U cells)const{
        if(!out||cells<2||cells>count)return;
        if(cells==count){for(U i=0;i<cells;i++)std::copy_n(knots[i].begin(),width,out[i].begin());return;}
        for(U i=0;i<cells;i++){
            U n=i*(count-1),lo=std::min(n/(cells-1),count-2);
            float t=float(n-lo*(cells-1))/float(cells-1);
            if(t==0||t==1){std::copy_n(knots[lo+U(t)].begin(),width,out[i].begin());continue;}
            for(U j=0;j<width;j++)for(U k=0;k<12;k++){
                float a=knots[lo][j].a[k],b=knots[lo+1][j].a[k];
                out[i][j].a[k]=a+(b-a)*t;
            }
        }
    }
};
} // namespace world3d
