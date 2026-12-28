#pragma once
#include "Contact.hpp"
#include <algorithm>
#include <cmath>

namespace world3d {
// The previous terrain remains useful briefly after the next camera sample.
// Use the inverse *raw* step to address the older image at the current eye.
// The remaining earlier step is already present in the displayed camera.
struct TerrainHandoff {
    Plane back{};
    float start=0,finish=0,span=0;
    bool fromStill=false;
    // A longer measured interval can span more pixels at the same walking
    // speed. Only straight motion is eligible for the extra distance. Keep
    // the short-frame cut limit and an absolute bound on the overlap.
    static float travelLimit(float ms){
        return std::clamp(.002f*ms,.36f,.46f);
    }
    static bool translation(const Plane& raw){
        const Plane identity;
        for(int i=0;i<9;++i)
            if(i!=3&&i!=6&&i!=7&&!(std::abs(raw.a[i]-identity.a[i])<.18f))return false;
        // A lateral stride also contributes horizontal shear.
        return std::min(std::abs(raw.a[3]),std::abs(raw.a[3]+raw.a[6]))<.18f;
    }
    // A stationary page may already contain its scenery.
    // Reproject it above the new backdrop and below the moving actors. Only
    // use this for translations. A turn, zoom or cut starts a clean page.
    bool depart(const Plane& raw,const Plane& previous,float ms){
        span=0;fromStill=false;
        if(!(ms>=64.f&&ms<=440.f))return false;
        const Plane identity;
        for(int i=0;i<9;++i)
            if(!(std::abs(previous.a[i]-identity.a[i])<.004f))return false;
        if(!translation(raw))return false;
        const float d=std::hypot(raw.a[6],raw.a[7]);
        if(!(d>.0034f&&d<travelLimit(ms))||!raw.inverse(back)||!back.clearOfHorizon(.6f))return false;
        start=0;finish=-1;
        span=std::min({.34f,56.f/ms,.08f/d});
        fromStill=true;
        return true;
    }
    bool begin(const Plane& raw,const Plane& previous,float gain,float left,float ms){
        span=0;fromStill=false;
        if(!(ms>=64.f&&ms<=440.f&&left>=0.f&&left<=1.f&&gain>0.f&&gain<=1.53f))return false;
        const float ax=previous.a[6],ay=previous.a[7],bx=raw.a[6],by=raw.a[7];
        const float length=ax*ax+ay*ay,step=bx*bx+by*by;
        const float limit=travelLimit(ms);
        if(!(length>.000012f&&step>.000012f&&step<limit*limit))return false;
        if(step>=.36f*.36f&&!translation(raw))return false;
        // A turn/cut or two unrelated camera axes make the earlier depth
        // correction unsuitable. Do not mix them or predict past either view.
        const float dot=ax*bx+ay*by;
        const float cross=std::abs(ax*by-ay*bx);
        if(!(cross<.29f*std::abs(dot)))return false;
        const float ratio=dot/length;
        if(!(std::abs(ratio)<18.f&&std::abs(ratio)>.04f))return false;
        if(!raw.inverse(back)||!back.clearOfHorizon(.6f))return false;
        start=left*gain;
        finish=-ratio*gain;
        span=std::min(.34f,56.f/ms);
        // Keep the effective reprojection bounded when a very short step
        // is followed by a much faster one, or the axes have diverged.
        if(step>=.36f*.36f||cross>=.16f*std::abs(dot)||std::abs(ratio)>=3.f||std::abs(ratio)<=.18f)
            span=std::min({span,.08f/std::sqrt(step),4.2f/std::abs(finish)});
        return true;
    }
    float weight(float t)const{
        if(!(span>0.f&&t>1.f-span&&t<=1.f))return 0.f;
        return .88f*(1.f-(1.f-t)/span);
    }
    float correction(float t)const{return t*start+(1.f-t)*finish;}
    Plane at(const Plane& camera,float t)const{return back*continueGround({},camera,t);}
};
struct TravelHistory {
    Matrix start{};
    Plane step{};
    U stamp=0;
    bool held=false,requested=false;
    // Only the visible page knows how much travel remains. Interleaved short
    // game frames may arrive arbitrarily often before that step is complete.
    // Sample this under the page lock, then consume once on the render thread.
    void visible(U stepStamp,float left,const Plane& shown){
        const float span=std::abs(shown.a[6])+std::abs(shown.a[7]);
        requested=stamp!=0&&stepStamp==stamp&&left>0.f&&left*span>.00025f;
    }
    bool update(bool continuous,bool travelling,U tick,const Matrix& old,const Matrix& current,const Plane& camera){
        held=false;
        if(!continuous){*this={};return false;}
        if(travelling){
            requested=false;start=old;step=camera;stamp=tick;
            return true;
        }
        if(!requested||std::memcmp(old.a,current.a,sizeof(old.a))){*this={};return false;}
        requested=false;held=true;
        return true;
    }
};
// An intermediate ground-plane warp is exact on the floor. A point above it
// (e.g. a sign or a roof) generally projects to a different position. Recover
// the previous clip position from this frame's D3D depth to measure that error.
struct Relief {
    Matrix back{};
    // A second parallel stride can arrive before the first has finished.
    // Carry only the remaining component along this step. Carrying the old
    // motion into a turn or a reversal makes the skyline run ahead.
    static float strideScale(const Plane& raw,const Plane& previous,float scale,float left){
        const float ax=raw.a[6],ay=raw.a[7],bx=previous.a[6],by=previous.a[7];
        const float norm=ax*ax+ay*ay;
        if(!(left>0.f&&left<=1.f&&norm>=.0005f&&bx*bx+by*by>=.00025f))return scale;
        const float unit=(ax*bx+ay*by)/norm;
        const float aside=(ax*by-ay*bx)/norm;
        if(unit>0.f&&std::abs(aside)<=.09f*unit)
            return std::min(scale+unit*left,1.52f);
        return scale;
    }
    static constexpr int pitch=24;
    static constexpr float cellLimit=.32f;
    static int columns(int pixels){return std::clamp((pixels+pitch-1)/pitch,4,256);}
    // A linear blend of two camera planes squeezes the floor in the middle
    // of a turn. Use a fractional Cayley transform, normalized to det(H)=1.
    // The returned matrix is the endpoint to pass to mix(I, endpoint, t).
    // For D=H-I the result after mixing is I + t D (I+(1-t) D/2)^-1.
    static Plane turn(const Plane& h,float t){
        if(!(t>0&&t<1))return h;
        const float* a=h.a;
        const float det=a[0]*(a[4]*a[8]-a[5]*a[7])-a[3]*(a[1]*a[8]-a[2]*a[7])
                       +a[6]*(a[1]*a[5]-a[2]*a[4]);
        if(!(det>.2f&&det<5.f))return h;
        const float k=1.f/std::cbrt(det);
        Plane delta,denom,inv;
        for(int i=0;i<9;++i){
            delta.a[i]=a[i]*k-delta.a[i];
            denom.a[i]+=.5f*(1.f-t)*delta.a[i];
        }
        if(!denom.inverse(inv))return h;
        Plane endpoint=delta*inv;
        for(int i=0;i<9;i+=4)endpoint.a[i]+=1.f;
        Plane mapped=continueGround({},endpoint,t);
        if(!mapped.clearOfHorizon(.06f)||!mapped.inverse(inv))return h;
        return endpoint;
    }
    bool prepare(const Matrix& last,const Matrix& current){
        double v[4][8]{};
        if(!std::memcmp(last.a,current.a,sizeof(last.a)))return false;
        // Solve transpose(current) * X = transpose(last) in double precision:
        // the eye can be thousands of units from the map's origin.
        for(int i=0;i<16;++i){
            if(!std::isfinite(current.a[i])||!std::isfinite(last.a[i]))return false;
            v[i/4][i%4]=current.a[i];v[i/4][4+i%4]=last.a[i];
        }
        for(int k=0;k<4;++k){
            int best=k;
            for(int i=k+1;i<4;++i)if(std::abs(v[i][k])>std::abs(v[best][k]))best=i;
            if(std::abs(v[best][k])<1e-10)return false;
            if(best!=k)std::swap(v[best],v[k]);
            double divisor=v[k][k];
            for(int j=k;j<8;++j)v[k][j]/=divisor;
            for(int i=0;i<4;++i)if(i!=k){
                double factor=v[i][k];
                for(int j=k;j<8;++j)v[i][j]-=factor*v[k][j];
            }
        }
        float motion=0;
        for(int i=0;i<16;++i){
            double value=v[i/4][4+i%4];
            if(!(std::abs(value)<1024))return false;
            back.a[i]=float(value);
            motion=std::max(motion,std::abs(back.a[i]-(i%5==0?1.f:0.f)));
        }
        // Most normalized depths are close to one. Center there before
        // converting the two large translation columns to floats.
        for(int i=0;i<4;++i)back.a[12+i]=float(v[3][4+i]+v[2][4+i]);
        return motion>.0001f;
    }
};
}
