#pragma once
#include "ActionBook.hpp"
#include "ArmArc.hpp"

namespace world3d {
// Match two already measured poses in world coordinates. Registration is
// independent of camera yaw, world translation and uniform character scale.
struct ActionMatch {
    using Book=ActionBook;
    using Sample=Book::Sample;
    using Bone=Book::Bone;
    struct Fit {
        Vec offset{};
        float scale=1,angle=0,error=1000,phase=0;
        U track=0;
        bool valid()const{return error<.04f;}
    };
    struct Observation {
        Vec measured[Book::limit]{},mean{};
        U indices[Book::pins]{},count=0;
        float variance=0;
        float span=0;
        bool creature=false;
        U end1=0,end2=0;
        struct Lever {U joint;Vec local,measured;};
        Lever probes[4]{};
        U probeCount=0;
        // A few endpoints disambiguate repeated wing, arm and weapon
        // positions. Keep the longest distinct levers in visible sections.
        template<class Part,class Point>
        void collect(const Book& book,const Part* rows,U n,const Point* data){
            for(const auto& tip:book.tips){
                if(tip.bone>=book.samples.width||tip.vertex>=tip.shape.vertices)continue;
                U at=0;
                for(;at<probeCount&&probes[at].joint!=tip.bone;at++){}
                if(at==probeCount&&at>=4){
                    at=0;
                    for(U k=1;k<probeCount;k++)
                        if(probes[k].local.length2()<probes[at].local.length2())at=k;
                }
                if(at<probeCount&&probes[at].local.length2()>=tip.offset.length2())continue;
                for(U j=0;j<n;j++){
                    auto& p=rows[j];
                    if(p.count!=tip.shape.vertices||p.shape<tip.shape||tip.shape<p.shape)continue;
                    Vec v=data[p.start+tip.vertex].place;
                    if(!Joint::valid(v))continue;
                    probes[at]={tip.bone,tip.offset,v};
                    if(at==probeCount)++probeCount;
                    break;
                }
            }
        }
        Fit check(Fit f,Sample a,Sample b=nullptr,float t=0)const{
            if(!probeCount||f.error>=.7f)return f;
            float c=std::cos(f.angle),s=std::sin(f.angle),error=0;
            for(U k=0;k<probeCount;k++){
                const auto& p=probes[k];
                auto v=a[p.joint].read();
                if(b){
                    auto w=b[p.joint].read();
                    v.q=v.q.blend(w.q,t);v.at=v.at*(1-t)+w.at*t;
                }
                Vec m=v.at+v.q.rotate(p.local);
                auto d=(p.measured-f.offset)*(1.f/f.scale)-Vec{c*m.x-s*m.y,s*m.x+c*m.y,m.z};
                error+=std::min(d.length2(),1.f);
            }
            f.error+=.1f*error/probeCount;
            return f;
        }
        // A creature can have four legs, claws, wings or no hands. Use
        // well-conditioned landmarks of its own rig instead of assuming
        // a humanoid gait. Reused materials are counted only once.
        template<class Part,class Point>
        bool observe(const Book& book,const Part* rows,U n,const Point* data){
            if(!book.creature()||!rows||!n||!data)return false;
            creature=true;
            collect(book,rows,n,data);
            const auto& g=book.geometry;
            Book::Mask seen;
            for(U j=0;j<n&&count<Book::pins;j++){
                const auto& p=rows[j];
                if(p.shape.vertices!=p.count)continue;
                auto* s=book.shape(p.shape);
                if(!s||s->first>g.joints.size()||s->count>g.joints.size()-s->first)continue;
                for(U k=0;k<s->count&&count<Book::pins;k++){
                    const auto& pin=g.joints[s->first+k];
                    if(!pin.id||pin.id>book.samples.width||std::max({pin.i,pin.j,pin.k})>=p.count)continue;
                    U at=pin.id-1;
                    if(!book.joints[at]||seen[at])continue;
                    Vec pivot;
                    if(!pin.locate([&](U i){return data[p.start+i].place;},pivot))continue;
                    seen[at]=true;
                    add(at,pivot);
                }
            }
            if(count<5)return false;
            mean=mean*(1.f/count);
            float best=0;
            for(U i=0;i<count;i++){
                U a=indices[i];auto& v=measured[a];v=v-mean;
                variance+=v.length2();
                for(U k=0;k<i;k++){
                    U b=indices[k];
                    float size=(v-measured[b]).length2();
                    if(size>best){best=size;end1=a;end2=b;}
                }
            }
            span=std::sqrt(best);
            return variance>.25f&&variance<30000&&span>.5f&&span<90.f;
        }
        void add(U slot,Vec pos){
            indices[count++]=slot;measured[slot]=pos;mean=mean+pos;
        }
        bool measure(const LegRig& legs,const ArmRig& arms){
            if(!legs.ready()||!arms.has(ArmRig::LWrist)||!arms.has(ArmRig::RWrist))return false;
            for(U j=0;j<Book::legCount;j++)add(j,legs.pos[j]);
            for(U j=0;j<Book::armCount;j++)if(arms.has(j))add(Book::legCount+j,arms.pin[j].at);
            if(count<10)return false;
            mean=mean*(1.f/count);
            for(U j=0;j<count;j++){
                auto& v=measured[indices[j]];
                v=v-mean;variance+=v.length2();
            }
            span=std::sqrt((measured[Book::ThighL]-measured[Book::CalfL]).length2());
            return variance>1&&variance<10000&&span>.5f&&span<25.f;
        }
        // Reject dissimilar actions using two feet and palms. Height
        // differences are invariant under a yaw and a vertical displacement.
        bool similarHeight(const Sample& s)const{
            if(creature){
                float scale=(s[end1].center()-s[end2].center()).length2()/(span*span);
                return scale>.06f&&scale<19.f;
            }
            U joint=Book::ThighL;
            Vec delta=s[joint].center()-s[Book::CalfL].center();
            float size=delta.length2();
            if(!(size>.1f))return false;
            float k=span/std::sqrt(size);
            if(!(k>.20f&&k<4.f))return false;
            float inv=1.f/k;
            for(U j:{Book::FootL,Book::FootR,Book::HandL,Book::HandR})
                if(std::abs((measured[j].z-measured[joint].z)*inv-
                   (s[j].pz-s[joint].pz)/256.f)>2.f)return false;
            return true;
        }
        template<class At> Fit solve(At at)const{
            Vec center{};
            float len=0,dot=0,cross=0,z=0;
            for(U j=0;j<count;j++){
                auto k=indices[j];
                Vec x=at(k),y=measured[k];
                center=center+x;
                len+=x.length2();
                dot+=x.x*y.x+x.y*y.y;
                cross+=x.x*y.y-x.y*y.x;
                z+=x.z*y.z;
            }
            center=center*(1.f/count);len-=center.length2()*count;
            float a=std::sqrt(dot*dot+cross*cross);
            if(!(len>1&&a>.1f))return {};
            float scale=(a+z)/len;
            if(!(scale>.24f&&scale<3.6f))return {};
            Vec root{center.x*dot/a-center.y*cross/a,center.x*cross/a+center.y*dot/a,center.z};
            float err=std::max(0.f,(variance-scale*(a+z))/(count*scale*scale));
            if(!(err<.7f))return {};
            // The covariance test loses precision near a perfect match.
            // Verify small residuals directly before ranking near-tied poses.
            if(err<.002f){
                float c=dot/a,s=cross/a;
                err=0;
                for(U j=0;j<count;j++){
                    U k=indices[j];
                    Vec p=at(k)-center;
                    Vec d=measured[k]-Vec{p.x*c-p.y*s,p.x*s+p.y*c,p.z}*scale;
                    err+=d.length2();
                }
                err/=count*scale*scale;
            }
            return {mean-root*scale,scale,std::atan2(cross,dot),err,0,0};
        }
        // Refine sub-frame time along an observed segment after aligning
        // both ends. Fitting poses first absorbs harmless yaw and scale.
        Fit refine(const Sample& a,const Sample& b,float& t)const{
            auto pa=solve([&](U i){return a[i].center();});
            auto pb=solve([&](U i){return b[i].center();});
            if(pa.error>=1.f||pb.error>=1.f)return {};
            float x=std::cos(pa.angle)*pa.scale,y=std::sin(pa.angle)*pa.scale;
            float u=std::cos(pb.angle)*pb.scale,v=std::sin(pb.angle)*pb.scale;
            float l=0,q=0;
            for(U j=0;j<count;j++){
                U k=indices[j];
                Vec p=a[k].center(),r=b[k].center();
                Vec begin=pa.offset+Vec{x*p.x-y*p.y,x*p.y+y*p.x,p.z*pa.scale};
                Vec end=pb.offset+Vec{u*r.x-v*r.y,u*r.y+v*r.x,r.z*pb.scale};
                Vec d=end-begin;
                l+=d.length2();
                q+=Joint::dot(d,measured[k]+mean-begin);
            }
            if(!(l>.00001f&&q>0&&q<l))return {};
            t=q/l;
            return check(solve([&](U k){return a[k].center()*(1-t)+b[k].center()*t;}),a,b,t);
        }
    };
    struct List {
        // Many attacks start from the exact same ready stance. Keep
        // alternative clips until both observations are available.
        static constexpr U capacity=32;
        Fit best[capacity]{};
        U used=0;
        void insert(Fit f){
            U i=0;
            while(i<used&&best[i].error<=f.error)++i;
            if(i==capacity)return;
            used=std::min(capacity,used+1);
            for(U j=used-1;j>i;--j)best[j]=best[j-1];
            best[i]=f;
        }
        // An equipped model can distinguish gestures with identical limbs
        // (for example different grips during knockdown). Never use a prop
        // to accept a pose that did not also fit the skeleton itself.
        void grips(const Book& book,const Vec* mount,U count){
            if(!used||!count||!mount)return;
            for(U k=0;k<used;k++){
                Fit& f=best[k];
                const auto& a=book.actions[f.track];
                U key=std::min(U(f.phase),a.length-2);
                auto pose=book.samples.from(a.first+key);
                float t=f.phase-key,c=std::cos(f.angle),s=std::sin(f.angle);
                float bestDistance=.25f;
                for(U j:{Book::Left,Book::Right,Book::Shield}){
                    Vec p=pose[0][j].center()*(1-t)+pose[1][j].center()*t;
                    Vec pivot=f.offset+Vec{p.x*c-p.y*s,p.x*s+p.y*c,p.z}*f.scale;
                    for(U i=0;i<count;i++)
                        bestDistance=std::min(bestDistance,(pivot-mount[i]).length2()/(f.scale*f.scale));
                }
                f.error+=bestDistance*.002f;
                U i=k;
                while(i&&best[i].error<best[i-1].error){std::swap(best[i],best[i-1]);--i;}
            }
        }
        void find(const Book& book,const Observation& o){
            used=0;
            for(U r=0;r<book.actions.size();r++){
                const auto& action=book.actions[r];
                auto frames=book.samples.from(action.first);
                Fit closest;
                Fit repeats[3]{};
                U index=0,repeat=0,other=0;
                for(U k=0;k<action.length;k++){
                    auto sample=frames[k];
                    if(!o.similarHeight(sample))continue;
                    Fit test=o.check(o.solve([&](U j){return sample[j].center();}),sample);
                    if(o.creature&&test.error<.00002f&&other<3){
                        // Fast cycles may revisit a pose at half-time,
                        // differing only in the rounding of one bone.
                        if(k+1<action.length&&(!other||k>repeats[other-1].phase+1)){
                            test.phase=float(k);test.track=r;
                            repeats[other++]=test;
                        }
                    }
                    if(test.error<closest.error){closest=test;index=k;repeat=0;}
                    else if(!o.creature&&!repeat&&test.error<.00002f&&test.error==closest.error&&k>index+1)
                        repeat=k;
                }
                if(closest.error>=.7f)continue;
                closest.phase=float(index);
                if(closest.error>.00001f){
                    for(U k=(index?index-1:0);k<=index&&k+1<action.length;k++){
                        float dt=0;
                        Fit f=o.refine(frames[k],frames[k+1],dt);
                        if(f.error<closest.error){closest=f;closest.phase=float(k)+dt;}
                    }
                }
                if(closest.valid()){
                    closest.track=r;
                    insert(closest);
                    for(U k=0;k<other;k++)if(std::abs(repeats[k].phase-closest.phase)>1.f)
                        insert(repeats[k]);
                    // A brief return to the windup can have identical
                    // landmarks. Keep both timings to avoid repeating it.
                    if(repeat&&closest.phase==float(index)&&repeat+1<action.length){
                        closest.phase=float(repeat);
                        insert(closest);
                    }
                }
            }
        }
        bool measure(const Book& book,const LegRig& legs,const ArmRig& arms){
            used=0;
            Observation o;
            if(!o.measure(legs,arms))return false;
            find(book,o);
            return used>0;
        }
    };
    struct Path {
        Fit from{},to{};
        float distance=0;
        bool select(const Book& book,const List& a,const List& b,U ms){
            float score=1000;
            distance=0;
            for(U i=0;i<a.used;++i)for(U j=0;j<b.used;++j){
                auto& x=a.best[i];auto& y=b.best[j];
                if(x.track!=y.track||x.track>=book.actions.size())continue;
                auto& track=book.actions[x.track];
                float n=y.phase-x.phase;
                if(n<-.001f&&track.loop){
                    // Only wrap a measured walk, run or rest. A spell or
                    // attack can also finish in the starting stance.
                    U group=track.code%100;
                    // A terminal key can equal frame zero exactly. Reaching it
                    // from the end never crosses into another animation.
                    if(y.phase!=0&&group!=0&&group!=7&&group!=8)continue;
                    n+=track.length-1;
                }
                if(!(n>.20f&&n<=13.5f&&n<track.length-1.f))continue;
                if(ms&&(n>ms*.080f+2.f||n+.6f<ms*.005f))continue;
                if(std::abs(x.scale-y.scale)>.04f*x.scale)continue;
                float e=x.error+y.error;
                if(ms)e+=std::min(16.f,std::abs(n-.03f*ms))*.0000001f;
                if(e>=score||x.error>a.best[0].error+.0025f||y.error>b.best[0].error+.0025f)continue;
                score=e;from=x;to=y;distance=n;
            }
            return distance>0;
        }
        Bone local(const Book& book,U joint,float f)const{
            // f==0 is the newest pose, f==1 the preceding one.
            auto& action=book.actions[from.track];
            float phase=from.phase+distance*(1.f-f);
            float last=float(action.length-1);
            if(action.loop&&phase>last)phase-=last;
            phase=std::clamp(phase,0.f,last);
            U low=std::min(U(phase),action.length-2);
            auto step=book.samples.from(action.first+low);
            return step[0][joint].read().blend(step[1][joint].read(),phase-low);
        }
    };
};
} // namespace world3d
