#pragma once
#include "Plan.hpp"

namespace world3d {
// Mapping between two camera planes at the local player's feet. The matrices
// in the capture are row-major D3D. A Plane stores a column-major GLES mat3.
struct Plane {
    float a[9]{1,0,0, 0,1,0, 0,0,1};
    static Plane ground(const Matrix& m,float z){
        auto v=m.a;
        return {{v[0],v[1],v[3],v[4],v[5],v[7],
            v[12]+z*v[8],v[13]+z*v[9],v[15]+z*v[11]}};
    }
    // Coordinates are relative to the contact. This keeps the inverse
    // well conditioned even on ramps far from the map origin.
    static Plane inclined(const Matrix& m,Vec contact,Vec slope){
        const auto* v=m.a;
        Vec o=project(m,contact);
        return {{v[0]+slope.x*v[8],v[1]+slope.x*v[9],v[3]+slope.x*v[11],
                 v[4]+slope.y*v[8],v[5]+slope.y*v[9],v[7]+slope.y*v[11],
                 o.x,o.y,o.z}};
    }
    Plane operator*(const Plane& p)const{
        Plane r{};
        for(int i=0;i<3;i++)for(int j=0;j<3;j++)
            r.a[j*3+i]=a[i]*p.a[j*3]+a[3+i]*p.a[j*3+1]+a[6+i]*p.a[j*3+2];
        return r;
    }
    bool inverse(Plane& out)const{
        Plane c{{a[4]*a[8]-a[5]*a[7],a[2]*a[7]-a[1]*a[8],a[1]*a[5]-a[2]*a[4],
                 a[5]*a[6]-a[3]*a[8],a[0]*a[8]-a[2]*a[6],a[2]*a[3]-a[0]*a[5],
                 a[3]*a[7]-a[4]*a[6],a[1]*a[6]-a[0]*a[7],a[0]*a[4]-a[1]*a[3]}};
        float k=c.a[0]*a[0]+c.a[1]*a[3]+c.a[2]*a[6];
        if(!(std::abs(k)>1e-6f))return false;
        for(float& x:c.a)x/=k;
        out=c;
        return true;
    }
    bool between(const Matrix& previous,const Matrix& current,float height){
        return map(ground(previous,height),ground(current,height));
    }
    bool ramp(const Matrix& previous,const Matrix& current,Vec contact,Vec slope){
        return map(inclined(previous,contact,slope),inclined(current,contact,slope));
    }
    // A turn around a confirmed, stationary contact can cover a larger
    // angle when one update is delayed. Keep a positive homogeneous
    // denominator over the whole view, including the control margins.
    bool clearOfHorizon(float fraction=.12f)const{
        return a[8]>0.f && std::abs(a[2])+std::abs(a[5])<a[8]*(1.f-fraction);
    }
    bool map(const Plane& previous,const Plane& current,bool pivot=false){
        Plane inverted;
        if(!previous.inverse(inverted))return false;
        Plane p=current*inverted;
        if(!(p.a[8]>.5f&&p.a[8]<1.7f))return false;
        float denom=p.a[8];
        for(float& v:p.a){
            v/=denom;
            if(!(std::abs(v)<3.f))return false;
        }
        // Reject abrupt cuts. Tiny wobbles from character idle motion stay still.
        if(std::abs(p.a[6])>.76f||std::abs(p.a[7])>.86f||p.a[0]<.45f||p.a[4]<.45f)return false;
        if(std::abs(p.a[2])+std::abs(p.a[5])>.57f){
            Plane reverse;
            if(!pivot||std::abs(p.a[6])>.16f||std::abs(p.a[7])>.16f||
               p.a[0]<.7f||p.a[4]<.7f||p.a[1]*p.a[3]>=0.f||
               !p.clearOfHorizon()||!p.inverse(reverse)||!reverse.clearOfHorizon(.05f))return false;
        }
        *this=p;
        return true;
    }
};
// Compose a new ground projection with the part of its predecessor that
// had not yet been displayed. A faster simulation step must not skip the
// last few centimetres of the previous movement.
inline Plane continueGround(const Plane& next,const Plane& previous,float left) {
    Plane p;
    left=std::clamp(left,0.f,1.f);
    for(int i=0;i<9;i++)p.a[i]+=(previous.a[i]-p.a[i])*left;
    return next*p;
}
inline float safeCarry(const Plane& next,const Plane& prior,float left){
    if(left<=0.f||continueGround(next,prior,left).clearOfHorizon(.06f))return left;
    float low=0.f,high=left;
    for(int i=0;i<8;i++){
        float f=(high+low)*.5f;
        if(continueGround(next,prior,f).clearOfHorizon(.06f))low=f;
        else high=f;
    }
    return low;
}
inline float remaining(float span, uint64_t dt) {
    return span>0.f?std::clamp(1.f-float(dt)*1.e-6f/span,0.f,1.f):0.f;
}
// Limit the change in speed when a new state arrives part way through a
// step. The short taper spends the last few percent of the step approaching
// the measured endpoint. It never predicts a position past that endpoint.
struct Pace {
    float distance=0,tail=0;
    float adjust(float estimate,float elapsed,const Pace& prior,float left){
        tail=0;
        if(estimate<=0||elapsed<12||elapsed>=480){distance=0;return estimate;}
        distance=std::min(480.f,elapsed+std::min(104.f,left*prior.distance));
        if(!prior.distance)return estimate;
        float cap=std::min(48.f,.28f*estimate);
        float span=std::clamp(estimate+std::clamp((distance-estimate)*.75f,-cap,cap),12.f,440.f);
        tail=std::min(std::min(28.f,.14f*span),440.f-span);
        return span;
    }
    float fraction(float span,uint64_t elapsed)const{
        float ms=float(elapsed)*.000001f;
#ifdef MOBILE_REMAINING
        return MOBILE_REMAINING(span,tail,ms);
#else
        if(!(span>0)||ms>=span+tail)return 0.f;
        if(tail<=0||ms<=span-tail)return remaining(span,elapsed);
        float end=span+tail-ms;
        return end*end/(4.f*span*tail);
#endif
    }
};
// All coordinates in a contact are texture UVs with origin at bottom left.
// A camera warp maps a screen point from the previous view into the new view.
// Composing in that plane keeps an actor, its shadow and the terrain together
// even while zooming, orbiting or interrupting an unfinished camera turn.
inline bool mapFoot(const Plane& p, Vec uv, Vec& mapped){
    float x=2.f*uv.x-1.f, y=2.f*uv.y-1.f;
    float w=p.a[2]*x+p.a[5]*y+p.a[8];
    if(!(w>.05f))return false;
    float k=.5f/w;
    mapped={.5f+(p.a[0]*x+p.a[3]*y+p.a[6])*k,
            .5f+(p.a[1]*x+p.a[4]*y+p.a[7])*k,0.f};
    return std::abs(mapped.x)<3.f&&std::abs(mapped.y)<3.f;
}
// Apparent size changes with distance even if an actor holds a pose.
// Only interpolate the camera magnification at the root, never the changing
// height of a crouch, weapon swing, jump or death animation.
struct ApparentSize {
    static float lens(const Matrix& vp) {
        const auto* v=vp.a;
        return std::sqrt(v[0]*v[0]+v[4]*v[4]+v[8]*v[8]);
    }
    static float ratio(float oldDepth,float oldLens,float depth,float lens) {
        if(!(oldDepth>1.f&&depth>1.f&&oldLens>0.f&&lens>0.f))return 1.f;
        const float k=depth*oldLens/(oldDepth*lens);
        if(!(k>=.52f&&k<=1.92f)||std::abs(1.f-k)<.001f)return 1.f;
        return k;
    }
    static float during(float start,float left){
        return start/(start+left*(1.f-start));
    }
};
struct GroundContacts {
    // GLES 3 guarantees at least 256 vertex uniform vectors. Entry zero
    // preserves screen interpolation when the batch or projection is invalid.
    static constexpr U limit=128;
    struct Step {
        Vec end,start,screen;
        U group=~U(0),previous=~U(0);
        bool planted=false,follow=false;
        bool verifiedOrigin=false;
        Footprint feet{};
        float size=1.f;
        U sequence=0,fromCells=0;
        float fromPhase=0;
        bool joined=false;
        float magnification(float left)const{return ApparentSize::during(size,left);}
        // A step changes the support, e.g. left to right foot. Only use
        // a measured sole when it remains planted in world coordinates.
        bool stable(const Step& prior)const{
            return feet.count>=4&&prior.feet.count>=4&&
                (feet.base-prior.feet.base).length2()<.12f*.12f;
        }
    };
    struct Offset {float x=0,y=0,zoom=1.f,phase=0.f;};
    using Corrections=std::array<Offset,limit>;
    static_assert(sizeof(Offset)==4*sizeof(float));
    std::array<Step,limit> steps{};
    U count=1;
    U add(const Plane& warp,Vec end,Vec screen,U group,U previous,bool planted=false,bool follow=false){
        Vec from;
        end.z=screen.z=0;
        if(count>=limit||!mapFoot(warp,end+screen,from))return 0;
        steps[count]={end,from,screen,group,previous,planted,follow};
        return count++;
    }
    struct Join {
        U checked=0,skipped=0,followed=0;
        float prior=0.f,after=0.f,foot=0.f;
        U soles=0,followSoles=0;
        float soleBefore=0.f,soleAfter=0.f;
    };
    // Mark the point the previous picture actually reached, including any
    // earlier interrupted turn. Endpoints of the original motion remain
    // untouched. Only a confirmed contact can move the start of a new step.
    Join inherit(const Plane& next, const GroundContacts& previous, float remaining,
                 const Plane& previousCamera={},float w=1,float h=1){
        Join stats;
        Plane toScreen,last;
        if(!continueGround(next,previousCamera,remaining).inverse(toScreen)||
           !continueGround({},previousCamera,remaining).inverse(last))return stats;
        auto pixels=[w,h](Vec d){return std::hypot(d.x*w,d.y*h);};
        for(U i=1;i<count;++i){
            Step& s=steps[i];
            if(s.previous==~U(0))continue;
            for(U j=1;j<previous.count;++j){
                const Step& before=previous.steps[j];
                if(before.group!=s.previous)continue;
                // The old camera's residual is part of the composed warp.
                // Only carry motion relative to the old terrain into this step.
                Vec a,b,displayed,trial;
                Vec reached=before.end+(before.start-before.end)*remaining;
                if(!mapFoot(next,before.end,a)||!mapFoot(next,reached,b)||!mapFoot(last,reached,displayed)){
                    ++stats.skipped;break;
                }
                const float acquired=before.magnification(remaining);
                if(s.follow==before.follow||s.verifiedOrigin)s.size=std::clamp(s.size*acquired,.48f,2.1f);
                Vec delta=b-a;
                if(delta.length2()<.16f)s.start=s.start+delta;
                if(!mapFoot(toScreen,s.start,trial)){++stats.skipped;break;}
                if(s.planted&&before.planted){
                    // The first cell of a measured sequence already contains the
                    // previous soles. A second boot correction would lift them twice.
                    const bool fixedFoot=!s.sequence&&s.stable(before);
                    // The atlas stores the new pose. The offset of a real
                    // stationary boot may change even if the body pivot does
                    // not. Register the observed vertices across this cut.
                    Vec shifted=displayed;
                    if(fixedFoot)
                        shifted=displayed+(before.feet.uv-before.end)*acquired-(s.feet.uv-s.end)*s.size;
                    float error=pixels(trial-shifted);
                    if(error>std::max(3.f,h*.13f) || (s.follow!=before.follow&&!s.verifiedOrigin)){
                        ++stats.skipped;break;
                    }
                    // Anchor the entire body to the old contact; the sampled
                    // pose displacement remains local to vertices above it.
                    Vec joined;
                    if(fixedFoot&& !mapFoot(continueGround(next,previousCamera,remaining),shifted,b)){
                        ++stats.skipped;break;
                    }
                    if(!mapFoot(toScreen,b,joined)){++stats.skipped;break;}
                    s.start=b;
                    float left=pixels(joined-shifted);
                    if(fixedFoot){
                        ++stats.soles;
                        if(s.follow)++stats.followSoles;
                        stats.soleBefore=std::max(stats.soleBefore,pixels(displayed-shifted));
                        stats.soleAfter=std::max(stats.soleAfter,left);
                    }
                    stats.prior=std::max(stats.prior,error);
                    stats.after=std::max(stats.after,left);
                    s.joined=true;
                    ++stats.checked;
                    if(s.follow){++stats.followed;stats.foot=std::max(stats.foot,left);}
                }
                break;
            }
        }
        return stats;
    }
    void evaluate(const Plane& camera,float left,Corrections& out)const{
        Plane inverse;
        if(!(left>0)||count<=1||!continueGround(Plane{},camera,left).inverse(inverse))return;
        for(U i=1;i<count;++i){
            const auto& s=steps[i];
            Vec projected;
            if(!mapFoot(inverse,s.end+(s.start-s.end)*left,projected))continue;
            Vec delta=projected-(s.end+s.screen*left);
            if(std::abs(delta.x)<.45f&&std::abs(delta.y)<.5f)
                out[i]={delta.x,delta.y,s.magnification(left)};
        }
    }
};

// Only use a ramp if two measured contacts agree on the incline. Reject
// stairs, isolated stones and grazing camera angles. Fall back to the last
// confirmed height without tilting the scene toward a different actor.
struct Ramp {
    bool known=false;
    Vec point{},gradient{};
    bool observe(const Plan& plan,const Matrix& view,Vec& slope){
        if(!plan.measuredFloor){known=false;return false;}
        Vec delta=plan.floorPoint-point;
        Vec candidate=(gradient+plan.gradient)*.5f;
        bool fit=known&&(gradient-plan.gradient).length2()<.0081f
               &&std::abs(delta.z-candidate.x*delta.x-candidate.y*delta.y)<.22f;
        known=true;point=plan.floorPoint;gradient=plan.gradient;
        float grade=candidate.length2();
        if(!fit||!(grade>.0001f&&grade<.4225f))return false;
        const auto* v=view.a;
        float normal=v[10]-v[2]*candidate.x-v[6]*candidate.y;
        if(!(normal*v[10]>.025f&&std::abs(normal)>.20f))return false;
        slope=candidate;
        return true;
    }
};

// A single early/late submission should not make motion stop, then speed up.
// Adapt to the measured game cadence instead of the display refresh rate.
struct Cadence {
    float mean=0,variation=0;
    float advance(float delta) {
#ifdef MOBILE_CADENCE
        return MOBILE_CADENCE(&mean,&variation,delta);
#else
        delta=std::clamp(delta,12.f,440.f);
        if(!mean){mean=delta;return delta;}
        float error=delta-mean;
        variation+=.22f*(std::abs(error)-variation);
        mean+=.28f*error;
        return std::clamp(mean+std::min(variation*.55f,32.f),12.f,440.f);
#endif
    }
};
} // namespace world3d
