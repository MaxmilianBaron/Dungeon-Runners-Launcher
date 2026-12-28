#pragma once
#include "Stream.hpp"
#include "VertexBounds.hpp"
#include "SkinIndex.hpp"
#include <algorithm>
#include <array>
#include <vector>

namespace world3d {
inline Vec project(const Matrix& m, Vec p){
    const auto* a=m.a;
    float w=p.x*a[3]+p.y*a[7]+p.z*a[11]+a[15];
    return {p.x*a[0]+p.y*a[4]+p.z*a[8]+a[12],
            p.x*a[1]+p.y*a[5]+p.z*a[9]+a[13],w};
}
inline Vec eye(const Matrix& m) {
    auto* a=m.a;
    return {-(a[0]*a[12]+a[1]*a[13]+a[2]*a[14]),
            -(a[4]*a[12]+a[5]*a[13]+a[6]*a[14]),
            -(a[8]*a[12]+a[9]*a[13]+a[10]*a[14])};
}
struct Volume {
    Vec lo{1e9f,1e9f,1e9f},hi{-1e9f,-1e9f,-1e9f};
    Vec center()const{return (lo+hi)*.5f;}
    Vec size()const{return hi-lo;}
    void include(Vec p) {
        lo.x=std::min(lo.x,p.x);lo.y=std::min(lo.y,p.y);lo.z=std::min(lo.z,p.z);
        hi.x=std::max(hi.x,p.x);hi.y=std::max(hi.y,p.y);hi.z=std::max(hi.z,p.z);
    }
    void include(const Volume& b){include(b.lo);include(b.hi);}
    Vec corner(int i)const{return {i&1?hi.x:lo.x,i&2?hi.y:lo.y,i&4?hi.z:lo.z};}
    bool bounds(const Byte* src,const Mesh& m,MeshPool arena={}) {
        U step=stride(m.fvf);
        const Byte* data=arena.at(src,m);
#if defined(__ARM_NEON)
        if(m.vertices>=8){
            Vec a,b;
            if(!positionRange(data,step,m.vertices,a,b))return false;
            include(a);include(b);
            return true;
        }
#endif
        Vec p;
        for(U j=0;j<m.vertices;++j){
            std::memcpy(&p,data+j*step,12);
            if(!(std::abs(p.x)<1e7f&&std::abs(p.y)<1e7f&&std::abs(p.z)<1e7f))return false;
            include(p);
        }
        return true;
    }
};
struct RectF {
    float l=1,t=1,r=-1,b=-1;
    bool valid()const{return r>l&&b>t;}
    void join(const RectF& p){
        l=std::min(l,p.l);r=std::max(r,p.r);
        t=std::min(t,p.t);b=std::max(b,p.b);
    }
    bool touches(const RectF& a)const{return !(a.r<l||r<a.l||a.b<t||b<a.t);}
    // Bottom-left origin. Round outwards once so even subpixel attachments survive.
    void align(int w,int h){
        l=std::max(0.f,std::floor(l*w)-1.f)/w;
        r=std::min(float(w),std::ceil(r*w)+1.f)/w;
        t=std::max(0.f,std::floor(t*h)-1.f)/h;
        b=std::min(float(h),std::ceil(b*h)+1.f)/h;
    }
};
// Static mesh ranges are append-only until the next bank generation. Index
// only surfaces that actually get queried, never an animated vertex buffer.
// A cell encloses consecutive faces to preserve the original order and hit
// budget even on overlapping floors, bridges and nearly degenerate surfaces.
struct SurfaceIndex {
    static constexpr U span=12, bins=512, maxCells=16384;
    struct Key{
        U start=0,vertices=0,triangles=0,fvf=0,offset=0;
        Matrix model{};
    };
    struct Range{
        Vec lo,hi;
        bool outside(Vec a, Vec b)const{
            return lo.x>b.x||hi.x<a.x||lo.y>b.y||hi.y<a.y||lo.z>b.z||hi.z<a.z;
        }
    };
    std::vector<Key> keys;
    std::vector<Range> cells;
    U epoch=0,generation=0;
    MeshPool last{};
    void begin(const Frame& f,MeshPool pool){
        if(f.epoch!=epoch||generation!=f.generation||last.data!=pool.data||last.bytes>pool.bytes){
            keys.clear();cells.clear();epoch=f.epoch;generation=f.generation;
        }
        last=pool;
    }
    const Range* find(const Mesh& m){
        if(m.start<capacity||m.triangles<2*span||!last.data)return nullptr;
        U count=(m.triangles+span-1)/span;
        if(count>maxCells)return nullptr;
        if(keys.empty())keys.resize(bins);
        auto& key=keys[(((m.start-capacity)>>2)*2654435761u)>>23];
        bool same=m.start==key.start&&m.vertices==key.vertices&&
            m.triangles==key.triangles&&m.fvf==key.fvf;
        if(same&&!std::memcmp(m.model.a,key.model.a,sizeof(Matrix)))return &cells[key.offset];
        // Reuse storage for an instance that moved. When the pool fills,
        // continue with the ordinary exact tests instead of evicting per frame.
        U offset=same?key.offset:U(cells.size());
        if(offset>maxCells-count)return nullptr;
        if(!same){
            if(!cells.capacity())cells.reserve(maxCells);
            cells.resize(offset+count);
        }
        key={m.start,m.vertices,m.triangles,m.fvf,offset,m.model};
        const auto* v=last.data+(m.start-capacity);
        U step=stride(m.fvf);
        const auto* idx=reinterpret_cast<const uint16_t*>(v+m.vertices*step);
        for(U i=0;i<count;++i){
            Volume box;
            U end=3*std::min((i+1)*span,m.triangles);
            for(U j=i*span*3;j<end;++j){
                if(idx[j]>=m.vertices)continue;
                Vec p;std::memcpy(&p,v+idx[j]*step,sizeof(p));
                box.include(point(m.model,p));
            }
            // Bounds include the tolerance of the barycentric tests and
            // round-off at large world coordinates.
            auto margin=[](float a,float b){return .0625f+(std::abs(a)+std::abs(b))*.00004f;};
            Vec pad{margin(box.lo.x,box.hi.x),margin(box.lo.y,box.hi.y),margin(box.lo.z,box.hi.z)};
            cells[offset+i]={box.lo-pad,box.hi+pad};
        }
        return &cells[offset];
    }
};
struct Piece {
    Skin skin;
    U topology=0,textureLayout=0;
    Volume bounds;
    RectF rect;
    bool visible=false, actor=false,cover=false;
    // A wide bounding box may cover the player even though the actual surface
    // passes to one side. Test only nearby triangles against the camera ray.
    bool obscures(const Byte* src,const Mesh& m,Vec origin,Vec look,MeshPool arena={},
                  const SurfaceIndex::Range* cells=nullptr)const{
        auto cross=[](Vec a,Vec b){return Vec{a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};};
        auto dot=[](Vec a,Vec b){return a.x*b.x+a.y*b.y+a.z*b.z;};
        auto v=arena.at(src,m);
        U step=stride(m.fvf);
        auto idx=reinterpret_cast<const uint16_t*>(v+m.vertices*step);
        auto at=[&](U i){ Vec p;std::memcpy(&p,v+i*step,12);return point(m.model,p); };
        Vec ray=look-origin;
        Volume path;path.include(origin);path.include(look);
        for(U i=0;i<m.triangles;i++,idx+=3){
            if(cells&&i%SurfaceIndex::span==0&&cells[i/SurfaceIndex::span].outside(path.lo,path.hi)){
                if(m.triangles-i<=SurfaceIndex::span)break;
                i+=SurfaceIndex::span-1;idx+=3*(SurfaceIndex::span-1);
                continue;
            }
            if(idx[0]>=m.vertices||idx[1]>=m.vertices||idx[2]>=m.vertices)continue;
            Vec p=at(idx[0]),b=at(idx[1])-p,c=at(idx[2])-p;
            Vec det=cross(ray,c);float d=dot(b,det);
            if(std::abs(d)<1e-6f)continue;
            Vec r=origin-p;
            float u=dot(r,det)/d;
            if(u<0.f||u>1.f)continue;
            Vec q=cross(r,b);
            float f=dot(ray,q)/d;
            if(f<0.f||u+f>1.f)continue;
            float dist=dot(c,q)/d;
            if(dist>0.f && dist<.94f)return true;
        }
        return false;
    }
    U group=0;
    // The full-resolution atlas shares the original depth buffer. Catch objects
    // crossing the near plane conservatively rather than clipping off held items.
    void projectTo(const Matrix& mvp,const Volume& object,const Matrix& model){
        bool crosses=false;
        unsigned sides=63;
        for(int i=0;i<8;i++){
            Vec q=point(model,object.corner(i));
            bounds.include(q);
            Vec c=project(mvp,q);
            unsigned out=((c.x< -c.z)?1:0)|((c.x>c.z)?2:0)|((c.y< -c.z)?4:0)|
                ((c.y>c.z)?8:0)|((c.z<.1f)?16:0)|((c.z>10000.f)?32:0);
            sides&=out;
            if(c.z<=.1f){crosses=true;continue;}
            float x=.5f+.5f*c.x/c.z,y=.5f+.5f*c.y/c.z;
            rect.l=std::min(rect.l,x);rect.r=std::max(rect.r,x);
            rect.t=std::min(rect.t,y);rect.b=std::max(rect.b,y);
        }
        if(crosses)rect={0,0,1,1};
        visible=sides==0;
    }
};
// Find a walkable triangle close to the soles. The same geometry is used
// in the scene pass, including floors built from rigid room meshes.
struct Support {
    static bool height(Vec foot, Vec a, Vec b, Vec c, float& z,Vec* tilt=nullptr){
        Vec d=foot-a,e=b-a,f=c-a;
        float area=e.x*f.y-e.y*f.x;
        if(std::abs(area)<1.e-6f)return false;
        float u=(d.x*f.y-d.y*f.x)/area;
        float v=(e.x*d.y-e.y*d.x)/area;
        if(u<-.00001f||v<-.00001f||u+v>1.00001f)return false;
        float nx=e.y*f.z-f.y*e.z,ny=f.x*e.z-e.x*f.z;
        if(nx*nx+ny*ny>area*area*2.25f)return false;
        z=a.z+u*e.z+v*f.z;
        if(!std::isfinite(z))return false;
        if(tilt)*tilt={-nx/area,-ny/area,0.f};
        return true;
    }
    static bool locate(Vec& foot,const Byte* src,const Mesh* meshes,
                       const std::vector<Piece>& pieces,MeshPool arena,U& budget,Vec* tilt=nullptr,
                       const float* priorFloor=nullptr,SurfaceIndex* index=nullptr){
        // A running stride can lift both boots. Only retain an already
        // measured floor and only if a fresh triangle confirms its height.
        // Changes the projection anchor, never the submitted mesh.
        const float gap=priorFloor?2.1f:1.6f;
        float z=foot.z,score=1.e9f;
        for(size_t k=0;k<pieces.size()&&budget;++k){
            const auto& p=pieces[k];const Mesh& m=meshes[k];
            if(p.actor||!p.visible||m.source>1||(m.flags&(Blend|NoDepth|Shadow|NoWrite)))continue;
            const auto& b=p.bounds;
            if(foot.x<b.lo.x||foot.x>b.hi.x||foot.y<b.lo.y||foot.y>b.hi.y||
               foot.z<b.lo.z-.85f||foot.z>b.hi.z+gap)continue;
            const Byte* v=arena.at(src,m);
            U step=stride(m.fvf);
            auto idx=reinterpret_cast<const uint16_t*>(v+m.vertices*step);
            auto at=[&](U i){ Vec a;std::memcpy(&a,v+i*step,12);return point(m.model,a); };
            auto* cells=index?index->find(m):nullptr;
            Vec low{foot.x,foot.y,foot.z-gap},high{foot.x,foot.y,foot.z+.85f};
            for(U i=0;i<m.triangles&&budget;i++,idx+=3){
                if(cells&&i%SurfaceIndex::span==0&&cells[i/SurfaceIndex::span].outside(low,high)){
                    U n=std::min(budget,std::min(SurfaceIndex::span,m.triangles-i));
                    budget-=n;
                    i+=n-1;idx+=3*(n-1);
                    continue;
                }
                --budget;
                if(idx[0]>=m.vertices||idx[1]>=m.vertices||idx[2]>=m.vertices)continue;
                float hit;
                Vec slope;
                if(!height(foot,at(idx[0]),at(idx[1]),at(idx[2]),hit,tilt?&slope:nullptr))continue;
                float diff=hit-foot.z;
                if(diff< -gap||diff>.85f)continue;
                if(diff< -1.6f&&(!priorFloor||std::abs(hit-*priorFloor)>.25f))continue;
                float quality=std::abs(diff)+(m.source==1?0.f:.3f);
                if(quality<score){z=hit;score=quality;if(tilt)*tilt=slope;}
                if(quality<.06f){foot.z=hit;return true;}
            }
        }
        foot.z=z;
        return score<1.e9f;
    }
};

// Read each immutable mesh once. Per-instance transforms are still applied for
// every draw. Dynamic, skinned or newly published buffers never share bounds.
struct VolumeCache {
    struct Entry {U start=0,vertices=0,fvf=0;Volume local;};
    std::vector<Entry> slots;
    U epoch=0,generation=0,hits=0;
    MeshPool last{};
    void begin(const Frame& f,MeshPool pool){
        if(f.epoch!=epoch||generation!=f.generation||last.data!=pool.data||last.bytes>pool.bytes){
            slots.clear();epoch=f.epoch;generation=f.generation;
        }
        last=pool;hits=0;
    }
    bool read(const Byte* src,const Mesh& m,Volume& out) {
        if(m.start<capacity)return out.bounds(src,m,last);
        if(slots.empty())slots.resize(2048);
        U slot=(((m.start-capacity)>>2)*2654435761u)>>21;
        auto& e=slots[slot];
        if(e.start==m.start&&e.vertices==m.vertices&&e.fvf==m.fvf){out=e.local;++hits;return true;}
        if(!out.bounds(src,m,last))return false;
        e={m.start,m.vertices,m.fvf,out};
        return true;
    }
};
// Inspect the lowest band of *animated* geometry only. The centre of the
// legs can move substantially during an idle pose with both feet planted.
// Capture the actual projected contact separately from the actor's pivot.
struct Footprint {
    Vec base{},uv{};
    U count=0;
    void sample(const Byte* src,const Mesh& m,const Matrix& vp,MeshPool arena,
                const Volume& body,U& budget){
        if(m.source!=2||m.vertices>budget||!m.vertices)return;
        budget-=m.vertices;
        float band=std::clamp(body.size().z*.021f,.1f,.42f);
        const Byte* vertices=arena.at(src,m);
        const U bytes=stride(m.fvf);
        Vec centre{},screen{};
        U n=0;
        for(U i=0;i<m.vertices;++i){
            Vec v;std::memcpy(&v,vertices+i*bytes,sizeof(v));
            v=point(m.model,v);
            if(!(v.z<=body.lo.z+band))continue;
            Vec p=project(vp,v);
            if(!(p.z>1.f && std::abs(p.x)<p.z*1.1f && std::abs(p.y)<p.z*1.1f))continue;
            centre=centre+v;
            screen=screen+Vec{.5f+.5f*p.x/p.z,.5f+.5f*p.y/p.z,0};
            ++n;
        }
        // Some parts are submitted again for an effect. Prefer the richer
        // contact instead of double-counting a pass or an isolated vertex.
        if(n>=4&&n>count){
            base=centre*(1.f/n);uv=screen*(1.f/n);count=n;
        }
    }
};
// Coherent clothing layers can arrive in a different order or in fewer
// passes. Keep a bounded, order-independent set of body parts, ignoring
// picks, effects and duplicate draws of the same piece.
struct Outfit {
    std::array<U,12> keys{};
    U count=0;
    void add(const Mesh& m) {
        if(m.source!=2||m.vertices<48)return;
        U key=mix(mix(mix(m.material,m.fvf),m.vertices),m.triangles);
        U i=0;
        while(i<count&&keys[i]<key)++i;
        if(i==keys.size()||(i<count&&keys[i]==key))return;
        if(count<keys.size())++count;
        for(U j=count-1;j>i;--j)keys[j]=keys[j-1];
        keys[i]=key;
    }
    bool agrees(const Outfit& b)const{
        U shared=0;
        for(U i=0,j=0;i<count&&j<b.count;){
            if(keys[i]<b.keys[j])++i;
            else if(keys[i]>b.keys[j])++j;
            else {++i;++j;++shared;}
        }
        return shared>=3&&shared*3>=std::min(count,b.count)*2&&shared*2>=std::max(count,b.count);
    }
};
struct Figure {
    Volume bounds;
    RectF rect;
    U identity=0,weight=0;
    // Anchor the body before assigning any rigid attachments. A sword, a
    // dropped prop, a cart or a lifted hand must never move the contact point.
    Vec anchor{},center{},tile{};
    Volume body;
    RectF silhouette;
    Footprint feet;
    bool shared=false,supported=false,follow=false;
    // A compact full-body mesh is the root of a distinct actor even when it
    // passes directly between the feet of a second, multi-piece actor.
    Outfit outfit;
    Skin skin;
    U linkSpan=0,linkFrom=0;
    U priorSlot=~U(0);
    bool keepFloor=false,together=false,resourceConflict=false;
    U core=0,coreIdentity=0;
    float reach2=0;
    Vec pivot{};
    static U root(const Mesh& m,const Volume& b){
        Vec d=b.size();
        if(m.vertices>=135 && d.z>=8.f && d.z<=27.f && std::max(d.x,d.y)<d.z*.8f)return 1;
        if(m.vertices>=550 && d.z>4.f && d.z<26.f && std::max(d.x,d.y)<d.z*2.5f)return 2;
        return 0;
    }
    void place(const Matrix& vp) {
        body=bounds;silhouette=rect;
        anchor=core?pivot:body.center();
        anchor.z=body.lo.z;
        center=project(vp,anchor);
    }
    void add(const Piece& p,const Mesh& m){
        rect.join(p.rect);
        bounds.include(p.bounds);
        outfit.add(m);
        if(m.source!=2)return;
        if(!skin.known()&&p.skin.known())skin=p.skin;
        // A shared root may have a uniquely identified sleeve or head.
        // Never decide between incompatible outfits by submission order.
        if(!resourceConflict&&skin.family==Skin::Actor&&skin.rig&&
           !skin.conflicts(p.skin)&&p.skin.family==Skin::Actor&&p.skin.resource){
            resourceConflict=skin.resource&&skin.resource!=p.skin.resource;
            skin.resource=resourceConflict?0:p.skin.resource;
            skin.choices={};
        }
        // An established skeleton is a more stable reference than the
        // accessory with the highest vertex count.
        if(core>=3){identity=coreIdentity;return;}
        if(m.source==2 && (m.vertices>weight||(m.vertices==weight&&m.identity>identity))){
            identity=m.identity;weight=m.vertices;
        }
    }
};
} // namespace world3d
