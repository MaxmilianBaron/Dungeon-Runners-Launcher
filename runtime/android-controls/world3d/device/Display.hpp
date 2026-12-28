#pragma once
#include <atomic>
#include "HudGles.hpp"
#include "Motion.hpp"
#include "SceneVertex.hpp"
#include "SurfaceUniforms.hpp"
#include "InstanceRuns.hpp"
#include "SurfaceSpans.hpp"
#include "StaticGroups.hpp"
#include "Light.hpp"
#include "GroundLayer.hpp"
#include "Scenery.hpp"
#include "Foreground.hpp"
#include "WaypointFx.hpp"
#include "ReliefGles.hpp"
#include "SparkGles.hpp"
#include <chrono>

namespace world3d {
inline uint64_t nanos(){
    using namespace std::chrono;
    return uint64_t(duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count());
}
inline const void* offset(U i){return reinterpret_cast<const void*>(uintptr_t(i));}
// Only the producer binds the offscreen framebuffers. The display context
// samples finished GL textures and a vertex buffer from the same share group.
// A fitted surface ends at the game frustum. There are no extra texels
// behind the controls to sample when the camera moves. Allow pixel rounding.
inline bool fittedView(float playable,int width){
    return playable*width>=width-1.f;
}
struct Picture {
    Layers world;
    ReliefField relief;
    SparkPage sparks;
    HudTarget gui;
    Plane camera;
    float duration=0,playable=1,unfinished=0,extension=0;
    Pace pace;
    U sampled=0;
    Plane cameraAt(float amount)const{
        return relief.valid?Relief::turn(camera,amount):camera;
    }
    void carryView(const Picture& old,const Plane& priorPlane){
        relief.inherit(old.relief,unfinished,camera,priorPlane);
        camera=continueGround(camera,priorPlane,unfinished);
        if(std::abs(camera.a[6])+std::abs(camera.a[7])>.004f)moving=true;
    }
    bool moving=false;
    U epoch=0,number=0,hud=0,approved=0;
    uint64_t timestamp=0;
    void destroy(){
        world.destroy();relief.destroy();sparks.destroy();gui.dispose();
    }
};
struct Display {
    // The UI can request the reading view between two game frames.
    std::atomic<bool> reading{false};
    Pipe pipe;
    Layers layers;
    Depth depth;
    U allocated=0,resident=0,uploadedBytes=0,bankGeneration=0;
    ImageCache cache;
    WorldLight light;
    WaypointFx waypoint;
    SparkProgram sparkProgram;
    ReliefProgram projectionFlow;
    ReliefField relief;
    SparkPage sparks;
    WorldDamage background;
    Scenery scenery;
    BackdropPolicy backdrop;
    GroundLayer land;
    // The generic scene program remains valid on devices that reject dynamic
    // vertex-uniform indexing or instancing at shader compilation time.
    struct TileShader {
        GLuint shader=0;
        GLint soft=-1,transforms=-1,view=-1,origin=-1,material=-1,eye=-1,sky=-1,spots=-1,glows=-1;
        void init(AAssetManager* mgr,bool solid=false,bool cutout=false){
            const char* mode=cutout?"#define INSTANCE_MODELS 1\n#define OPAQUE_ONLY 1\n#define MASK_HALF 1\n":solid?"#define INSTANCE_MODELS 1\n#define OPAQUE_ONLY 1\n":"#define TERRAIN_ONLY 1\n";
            shader=program(mgr,"world3d/surface.vert","world3d/surface.frag",mode);
            if(!shader)return;
            glUseProgram(shader);
            auto location=[this](const char* name){return glGetUniformLocation(shader,name);};
            transforms=location("transforms[0]");
            view=location("viewProjection");
            material=location("material");eye=location("camera");sky=location("horizon");
            origin=location("sunOrigin");spots=location("lamps[0]");glows=location("radiance[0]");
            if(cutout)glUniform4f(location("material"),0.f,128.f/255.f,0.f,1.f);
            glUniform1i(location("diffuse"),0);
            glUniform1i(location("detail"),1);
            glUniform1i(location("sunlight"),3);
            soft=location("hasFloorMask");
            glUniform1i(location("floorMask"),6);
            glUniform1i(location("soil"),5);
            glUniform4f(location("exposure"),207.f,483.f,.93f,.055f);
            glUniform4f(location("tint"),1.f,1.f,1.f,1.f);
            if(transforms<0||view<0||glGetError()!=GL_NO_ERROR)destroy();
        }
        void select(const WorldLight& sun,const Matrix& vp,Vec from,Vec horizon)const {
            glUseProgram(shader);
            glUniformMatrix4fv(view,1,GL_FALSE,vp.a);
            glUniform4f(eye,from.x,from.y,from.z,0);
            glUniform3f(sky,horizon.x,horizon.y,horizon.z);
            glUniform3f(origin,sun.center.x,sun.center.y,sun.center.z);
            if(soft>=0){
                glUniform1i(soft,sun.floor.valid);
                glActiveTexture(GL_TEXTURE6);glBindSampler(6,0);
                glBindTexture(GL_TEXTURE_2D,sun.floor.valid?sun.floor.texture:0);
                glActiveTexture(GL_TEXTURE0);
            }
            sun.apply(spots,glows);
        }
        void draw(GroundLayer& layer, ImageCache& cache, const WorldLight& sun,
                  const Matrix& vp,Vec from,Vec horizon)const {
            select(sun,vp,from,horizon);
            layer.draw(cache,transforms,material,-1,-1,-1,true);
        }
        void destroy(){glDeleteProgram(shader);shader=0;}
    } terrain,solid,leaves;
    std::vector<Byte> surfacePass;
    U selectPasses(const Mesh* list,U count){
        return SurfaceSpans::assign(surfacePass,plan,runs,land.replaced,count,[&](U i){
            const auto& image=cache.entries[list[i].material];
            return SurfaceSpans::choose(list[i],image.opaque,image.light,solid.shader,leaves.shader);
        });
    }
    HudLayer panels;
    Plan plan;
    InstanceRuns runs;
    StaticGroups groups;
    Foreground foreground;
    GLuint coverIndices=0;
    GLuint groupsVB=0;
    bool groupSupport=false;
    void discardGroups(){
        if(groupsVB)glDeleteBuffers(1,&groupsVB);
        groupsVB=0;
        groups=StaticGroups{};
    }
    bool prepareGroups(const Mesh* list,const Frame& f){
        if(!repeated||!groupSupport||!groups.build(plan,list,f,runs,land.replaced,surfacePass))return false;
        if(!groups.changed)return true;
        if(!groupsVB){
            glGenBuffers(1,&groupsVB);
            if(!groupsVB){groups.invalidate();return false;}
            glBindBuffer(GL_ARRAY_BUFFER,groupsVB);
            glBufferData(GL_ARRAY_BUFFER,StaticGroups::budget,nullptr,GL_DYNAMIC_DRAW);
            if(glGetError()!=GL_NO_ERROR){discardGroups();return false;}
        }else glBindBuffer(GL_ARRAY_BUFFER,groupsVB);
        glBufferSubData(GL_ARRAY_BUFFER,groups.dirty,groups.storage.size()-groups.dirty,
                        groups.storage.data()+groups.dirty);
        if(glGetError()==GL_NO_ERROR)return true;
        discardGroups();
        return false;
    }
    bool repeated=false;
    Motion smooth;
    TravelHistory travel;
    SurfaceUniforms regular;
    GLint rail=-1;
    GLuint vb=0,staticBuffer=0,scene=0,compose=0;
    GLint warp=-1,prior=-1;
    U epoch=0,last=0,shown=0,frames=0,failures=0;
    U hud=0,approved=0,interval=0;
    uint64_t received=0;
    int w=0,h=0;
    bool drawable=false,good=false;
    float playable=1.f,extension=0;
    U edgeTime=0;
    GLuint use[maxImages]{};
    bool init(Byte* data,AAssetManager* mgr){
        if(!pipe.attach(data))return false;
        scene=program(mgr,"world3d/surface.vert","world3d/surface.frag","#define INSTANCE_MODELS 1\n");
        repeated=scene!=0;
        if(!repeated)scene=program(mgr,"world3d/surface.vert","world3d/surface.frag");
        compose=program(mgr,"world3d/compose.vert","world3d/compose.frag");
        if(!scene||!compose||!light.init(mgr,scene))return false;
        waypoint.init(mgr);sparkProgram.init(mgr);
        projectionFlow.init(mgr);
        terrain.init(mgr);
        if(repeated){solid.init(mgr,true);leaves.init(mgr,true,true);}
        groupSupport=repeated&&glGetAttribLocation(scene,"objectSlot")==7&&
                (!solid.shader||glGetAttribLocation(solid.shader,"objectSlot")==7)&&
                (!leaves.shader||glGetAttribLocation(leaves.shader,"objectSlot")==7);
        regular.init(scene,repeated);
        glUseProgram(compose);
        glUniform1i(glGetUniformLocation(compose,"base"),0);
        warp=glGetUniformLocation(compose,"warp");
        prior=glGetUniformLocation(compose,"previous");
        rail=glGetUniformLocation(compose,"rail");
        glGenBuffers(1,&vb);glGenBuffers(1,&staticBuffer);
        glPixelStorei(GL_UNPACK_ALIGNMENT,1);
        cache.init();
        if(!panels.init(mgr))panels.destroy();
        good=glGetError()==GL_NO_ERROR;
        return good;
    }
    void close(){
        pipe.release();
        if(pipe.c)store(&pipe.c->accept,0);
        relief.destroy();projectionFlow.destroy();
        sparks.destroy();sparkProgram.destroy();waypoint.destroy();scenery.destroy();solid.destroy();leaves.destroy();terrain.destroy();land.reset();light.destroy();panels.destroy();layers.destroy();depth.destroy();cache.destroy();glDeleteBuffers(1,&vb);glDeleteBuffers(1,&staticBuffer);
        allocated=resident=uploadedBytes=bankGeneration=0;
        discardGroups();
        glDeleteProgram(scene);glDeleteProgram(compose);
        glDeleteBuffers(1,&coverIndices);coverIndices=0;
        smooth.reset();travel={};plan.focus={};
    }
    void resize(int width,int height){
        w=width;h=height;
        scenery.destroy();background.reset();backdrop={};
        smooth.reset();travel={};plan.focus={};
        panels.visible=false;
        store(&pipe.c->uiAccepted,0);
        drawable=false;
    }
    void reset(U active){
        background.reset();
        backdrop={};
        scenery.destroy();
        epoch=active;bankGeneration=uploadedBytes=0;groups.invalidate();
        last=shown=hud=approved=failures=0;
        received=0;drawable=false;edgeTime=0;extension=0;smooth.reset();travel={};plan.focus={};light.reset();land.reset();
        store(&pipe.c->accept,0);
        panels.reset();
        store(&pipe.c->uiAccepted,0);
        if(!active){sparks.destroy();relief.destroy();layers.destroy();depth.destroy();cache.clear();discardGroups();}
    }
    // State is private to one pass. A terrain batch, HUD paint or context
    // switch invalidates it. Geometry and draw order remain authoritative.
    struct SceneBindings : SceneVertex {
        const SurfaceUniforms* program=nullptr;
        U cull=unknown, cutaway=unknown, alpha=unknown;
        U illumination=unknown,tint=unknown,write=unknown;
        U textures[6]{},samplers[6]{};
        U calls=0, textureBinds=0, uniforms=0;
        Byte fast=generalPass;
        bool overlap=false;
        float material[4]{};
        const Matrix* pose=nullptr;
        void bind(U slot,GLuint name,GLuint sampler){
            if(textures[slot]!=name){
                if(slot)glActiveTexture(GL_TEXTURE0+slot);
                glBindTexture(GL_TEXTURE_2D,name);
                if(slot)glActiveTexture(GL_TEXTURE0);
                textures[slot]=name;
                ++textureBinds;
            }
            if(samplers[slot]!=sampler){
                glBindSampler(slot,sampler);
                samplers[slot]=sampler;
            }
        }

    };
    void draw(const Mesh& m,const Piece& piece,SceneBindings& s,U step,
              U count=1,const Matrix* batch=nullptr,bool packed=false,U reduced=0){
        store(&pipe.c->stage,step);
        U bits=m.flags;
        U cull=bits&(FrontCull|BackCull);
        if(cull!=s.cull){
            if(cull){
                glEnable(GL_CULL_FACE);glCullFace(cull&FrontCull?GL_FRONT:GL_BACK);
            }else glDisable(GL_CULL_FACE);
            s.cull=cull;
        }
        bool cover=piece.cover;
        if(!s.fast&&s.cutaway!=U(cover)){
            glUniform1f(s.program->mask,cover?float(w)/float(h):0.f);
            s.cutaway=U(cover);++s.uniforms;
        }
        const auto sampler=cache.samplers[(bits>>6)&3];
        s.bind(0,use[m.material],sampler);
        GLuint extra=cache.entries[m.material].light;
        if(!s.fast&&s.illumination!=U(bool(extra))){
            glUniform1f(s.program->glow,extra?1.f:0.f);
            s.illumination=U(bool(extra));++s.uniforms;
        }
        if(extra)s.bind(2,extra,sampler);
        if(secondary(m))s.bind(1,use[secondary(m)],cache.samplers[0]);
        bool fx=m.source==3;
        bool ground=m.source==1;
        GLuint soil=ground&&!secondary(m)?cache.entries[m.material].soil:0;
        if(soil)s.bind(5,soil,cache.samplers[0]);
        bool blend=(bits&Blend)||cover;
        const U write=!(bits&NoWrite)&&!cover;
        if(s.write!=write){glDepthMask(write?GL_TRUE:GL_FALSE);s.write=write;}
        const U alpha=!blend?0u:bits&Multiply?1u:bits&Add?((m.blend&255)==2?2u:3u):4u;
        if(s.alpha!=alpha){
            if(alpha){
                glEnable(GL_BLEND);
                if(alpha==1)glBlendFuncSeparate(GL_DST_COLOR,GL_ZERO,GL_ZERO,GL_ONE);
                else if(alpha<4)glBlendFuncSeparate(alpha==2?GL_ONE:GL_SRC_ALPHA,GL_ONE,GL_ZERO,GL_ONE);
                else glBlendFuncSeparate(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA,GL_ONE,GL_ONE_MINUS_SRC_ALPHA);
            }else glDisable(GL_BLEND);
            s.alpha=alpha;
        }
        float cut=bits&Alpha?float(m.ref)/255.f:.007f;
        if(!blend&&!ground&&!fx)cut=std::max(cut,.40f);
        if(ground)cut=.0f;
        if(blend&&!(bits&Add))cut=std::max(cut,.02f);
        const float params[]={fx?1.f:0.f,cut,
                             soil?3.f:secondary(m)?2.f:ground?1.f:0.f,fx&&(bits&Mod2)?1.35f:1.f};
        if(!s.fast&&(!s.material[3]||std::memcmp(params,s.material,sizeof(params)))){
            glUniform4fv(s.program->material,1,params);std::memcpy(s.material,params,sizeof(params));++s.uniforms;
        }
        const U color=(bits&UseTint)?m.tint&0xffffffu:0xffffffu;
        if(!s.fast&&s.tint!=color){
            glUniform4f(s.program->tint,float((color>>16)&255)/255.f,float((color>>8)&255)/255.f,
                       float(color&255)/255.f,1.f);
            s.tint=color;++s.uniforms;
        }
        const GLint target=s.fast==leafPass?leaves.transforms:s.fast?solid.transforms:s.program->model;
        if(count>1){
            glUniformMatrix4fv(target,GLsizei(count),GL_FALSE,batch->a);s.pose=&m.model;++s.uniforms;
        }else if(!s.pose||std::memcmp(s.pose,&m.model,sizeof(Matrix))){
            glUniformMatrix4fv(target,1,GL_FALSE,m.model.a);s.pose=&m.model;++s.uniforms;
        }
        store(&pipe.c->stage,100000u+step);
        s.setVertex(m,packed?groupsVB:m.start<capacity?vb:staticBuffer);
        if(packed){
            const U at=gpuOffset(m,0)+m.vertices*32+m.triangles*6;
            glEnableVertexAttribArray(7);
            glVertexAttribPointer(7,1,GL_UNSIGNED_BYTE,GL_FALSE,1,offset(at));
        }
        store(&pipe.c->stage,200000u+step);
        const void* start=offset(gpuOffset(m,0)+m.vertices*stride(m.fvf));
        if(reduced){
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,coverIndices);
            glDrawRangeElements(GL_TRIANGLES,0,m.vertices-1,GLsizei(reduced),GL_UNSIGNED_SHORT,nullptr);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,s.buffer);
        }else if(!packed&&count>1)
            glDrawElementsInstanced(GL_TRIANGLES,GLsizei(m.triangles*3),GL_UNSIGNED_SHORT,
                                    start,GLsizei(count));
        else glDrawRangeElements(GL_TRIANGLES,0,m.vertices-1,GLsizei(m.triangles*3),GL_UNSIGNED_SHORT,start);
        if(packed){
            s.pose=nullptr;
            glDisableVertexAttribArray(7);glVertexAttrib1f(7,0.f);
        }
        ++s.calls;
        store(&pipe.c->stage,300000u+step);
        if(s.overlap)cache.window.submit(s.calls);
        else cache.submit(s.calls);
    }
    WorldDamage::Clip repairWorld(const Mesh* list,const Frame& f){
        WorldDamage::View key{};
        key.epoch=f.epoch;key.generation=f.generation;
        key.zone=land.map.zone;key.revision=depth.revision;
        key.lighting=light.drawn;key.sky=f.horizon;
        key.w=w;key.h=h;key.camera=f.view;key.projection=f.projection;
        key.projection.a[0]*=playable;
        static_assert(WorldLight::limit==3);
        for(U j=0;j<WorldLight::limit;j++){
            const auto& spot=light.spots[j];
            if(!spot.image)continue;
            auto at=key.lamps+7*j;
            at[0]=spot.position.x;at[1]=spot.position.y;at[2]=spot.position.z;
            at[3]=spot.range;
            at[4]=spot.color.x;at[5]=spot.color.y;at[6]=spot.color.z;
        }
        if(background.begin(key,f.count)){
            if(!sparks.valid)waypoint.dirty(background,w,h);
            if(land.map.generated)background.fresh.ground.push_back(land.map.rooms.revision);
            for(const auto& part:land.visible)background.fresh.ground.push_back(part.tile|(part.side<<16));
            for(U i=0;i<f.count;++i){
                const auto& p=plan.items[i];
                if(!p.visible||land.replaced[i])continue;
                const auto& m=list[i];
                const auto& entry=cache.entries[m.material];
                U flags=U(bool(entry.light))|(U(bool(entry.soil))<<1)|(U(surfacePass[i])<<2);
                background.add(i,m,p,entry.key,cache.entries[secondary(m)].key,flags);
            }
        }
        // The static grouping path cannot contain a streamed buffer. An
        // instance run can straddle it even if the buffer is not in the run.
        if(background.available&&background.cut<f.count&&
           list[background.cut].source<=1&&runs.crosses(background.cut))
            background.available=false;
        const auto clip=background.finish(layers.stamp);
        auto& ctrl=*pipe.c;
        store(&ctrl.worldArea,U((clip.right-clip.left)*(clip.top-clip.bottom)));
        if(clip.empty())store(&ctrl.worldReused,load(&ctrl.worldReused)+1);
        else if(!clip.full(w,h))store(&ctrl.partialWorld,load(&ctrl.partialWorld)+1);
        return clip;
    }
    bool inside(U i,const WorldDamage::Clip& clip,bool grouped)const{
        if(grouped&&groups.parts[i].count>1){
            for(U k=i;k<i+groups.parts[i].count;k++)if(clip.intersects(background.extent[k]))return true;
        }else for(U k=i,n=0;n<runs.size[i];n++){
            if(clip.intersects(background.extent[k]))return true;
            if(n+1<runs.size[i])k=runs.next[k];
        }
        return false;
    }
    bool resolveTexture(U id,const Frame& f){
        if(!use[id])use[id]=cache.get(id,pipe,f);
        return use[id]!=0;
    }

    void recordPlan(const Frame& f){
        store(&pipe.c->phase,2);
        store(&pipe.c->actors,U(plan.figures.size()));
        store(&pipe.c->supported,plan.supported);
        store(&pipe.c->boundsReused,plan.volumes.hits);
        store(&pipe.c->attachments,plan.held);
        store(&pipe.c->offscreen,plan.culled);
        store(&pipe.c->merged,plan.merged);
        store(&pipe.c->visible,f.count-plan.culled);
    }

    bool prepareLandscape(const Byte* src,const Mesh* list,const Frame& f,const Matrix& combined,const MeshPool& pool){
        if(!layers.make(w,h,depth))return false;
        glActiveTexture(GL_TEXTURE0);
        glBindSampler(0,0);glBindSampler(1,0);glBindSampler(2,0);
        glActiveTexture(GL_TEXTURE5);glBindTexture(GL_TEXTURE_2D,cache.white);
        glActiveTexture(GL_TEXTURE2);
        glBindTexture(GL_TEXTURE_2D,cache.white);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D,cache.white);
        glActiveTexture(GL_TEXTURE0);
        cache.begin(f);
        store(&pipe.c->phase,3);
        land.progress=&pipe.c->stage;
        land.halfView=playable;
        land.prepare(load(&pipe.c->mapKey),src,list,f.count,combined,cache,pool,4,f.generation);
        store(&pipe.c->phase,4);
        // The coverage of the original viewport never changes. Lighten
        // the wider margins only as the current floor is confirmed.
        const float amount=std::min(U(f.time-edgeTime),100u)/480.f;
        edgeTime=f.time;
        extension=std::clamp(extension+(land.visible.empty()?-amount:amount),0.f,1.f);
        store(&pipe.c->landConfirmed,land.matched);
        store(&pipe.c->landVbo,U(land.map.bytes.size()));
        std::fill_n(use,f.materials+1,0u);
        for(U i=0;i<f.count;++i){
            const auto& m=list[i];
            if(!plan.items[i].visible||land.replaced[i])continue;
            const U overlay=secondary(m);
            if(overlay&&!resolveTexture(overlay,f))return false;
            if(!resolveTexture(m.material,f))return false;
        }
        land.prepareEdges(cache,f.materials);
        store(&pipe.c->landFringe,land.extra);
        store(&pipe.c->landTextures,land.textureBytes);
        store(&pipe.c->phase,5);
        return true;
    }

    bool uploadGeometry(const Byte* src,const Frame& f,const MeshPool& pool){
        glUseProgram(scene);
        glBindBuffer(GL_ARRAY_BUFFER,vb);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,vb);
        // The worker has finished its previous job before reusing this VBO.
        // Reallocating on each tiny variation in the vertex count makes some
        // mobile drivers keep multiple copies of a multi-megabyte buffer.
        if(bankGeneration!=f.generation||pool.bytes<uploadedBytes){
            uploadedBytes=0;
            background.reset();
            groups.invalidate();
            bankGeneration=f.generation;
        }
        // Stream transient poses and panels independently. Updating this
        // short prefix must not invalidate previously submitted static meshes.
        if(allocated<f.vertexBytes||allocated>f.vertexBytes+3u*MiB){
            allocated=(f.vertexBytes+MiB/2-1)&~(MiB/2-1);
            glBufferData(GL_ARRAY_BUFFER,allocated,nullptr,GL_DYNAMIC_DRAW);
            if(glGetError()!=GL_NO_ERROR){allocated=0;return false;}
        }
        if(f.vertexBytes){
            glBufferSubData(GL_ARRAY_BUFFER,0,f.vertexBytes,src+payload);
            if(glGetError()!=GL_NO_ERROR)return false;
        }
        if(resident<pool.bytes||resident>pool.bytes+3u*MiB){
            resident=(pool.bytes+MiB/2-1)&~(MiB/2-1);
            uploadedBytes=0;
            glBindBuffer(GL_ARRAY_BUFFER,staticBuffer);
            glBufferData(GL_ARRAY_BUFFER,resident,nullptr,GL_STATIC_DRAW);
            if(glGetError()!=GL_NO_ERROR){resident=0;return false;}
        }
        U extra=pool.bytes-uploadedBytes;
        if(extra){
            glBindBuffer(GL_ARRAY_BUFFER,staticBuffer);
            glBufferSubData(GL_ARRAY_BUFFER,uploadedBytes,extra,pool.data+uploadedBytes);
            if(glGetError()!=GL_NO_ERROR)return false;
            uploadedBytes=pool.bytes;
        }
        store(&pipe.c->bankUpload,extra);
        store(&pipe.c->hudPayload,tailSize(f));
        return true;
    }

    static Vec skyColor(const Frame& f){
        Vec sky{.34f,.42f,.49f};
        if(f.horizon){
            Vec tint{float((f.horizon>>16)&255),float((f.horizon>>8)&255),float(f.horizon&255)};
            if(tint.length2()>750.f)sky=tint*(1.f/255.f);
        }
        return sky;
    }

    void configureScene(const Matrix& combined,Vec from,Vec sky){
        regular.view(plan,combined,from,sky,w,h);
        glEnableVertexAttribArray(0);
        glVertexAttrib3f(1,0,0,1);
        glVertexAttrib4f(2,1,1,1,1);
        glVertexAttrib2f(3,0,0);
        glFrontFace(GL_CW);
        glDisable(GL_CULL_FACE);
        glDepthFunc(GL_LEQUAL);
        glViewport(0,0,w,h);
        glClearDepthf(1);
    }

    void retireImages(Control& c){
        U pressure=load(&c.pressure);
        cache.retire(pressure);
        panels.retire(pressure);
        store(&c.textureBytes,cache.used);
        store(&c.retiredKiB,cache.reclaimed);
        store(&c.retainedImages,cache.retained);
        store(&c.savedImagesKiB,cache.savedKiB);
        store(&c.reloadedKiB,cache.reloadedKiB);
        store(&c.uploadedKiB,cache.uploadedKiB);
        store(&c.sparePanelBytes,cache.panelSavings);
    }

    bool ingest(const Byte* src,const Frame& f){
        store(&pipe.c->phase,1);
        if(!valid(f,epoch)||!finite(f.view)||!finite(f.projection)||f.count==0||
           f.dropped||f.missing)return false;
        MeshPool pool{pipe.data+bankStart,load(&pipe.c->bankBytes)};
        if(pool.bytes>bankCapacity||(pool.bytes&3)||(!pool.bytes&&!f.vertexBytes))return false;
        auto* list=reinterpret_cast<const Mesh*>(src+sizeof(Frame));
        uint64_t start=nanos();
        Matrix projection=f.projection;
        playable=float(f.viewWidth)*h/(float(f.viewHeight)*w);
        projection.a[0]*=playable;
        Matrix combined=multiply(f.view,projection);
        if(!plan.build(src,f,combined,w,h,pool))return false;
        recordPlan(f);
        uint64_t prepared=nanos();
        store(&pipe.c->prepareUs,U((prepared-start)/1000));
        const auto priorView=smooth.last;
        const U priorTick=smooth.tick;
        smooth.prepare(plan,combined,f,w,h);
        const bool travelling=smooth.duration>0.f&&smooth.moving&&smooth.onFloor&&
                (std::abs(smooth.camera.a[6])+std::abs(smooth.camera.a[7])>.004f);
        travel.update(smooth.duration>0.f&&smooth.onFloor,travelling,
                                          f.time,priorView,combined,smooth.camera);
        if(!prepareLandscape(src,list,f,combined,pool))return false;
        if(!uploadGeometry(src,f,pool))return false;
        uint64_t uploaded=nanos();
        store(&pipe.c->uploadUs,U((uploaded-prepared)/1000));
        Vec from=eye(f.view);
        store(&pipe.c->phase,6);
        // A cache trim must not move shadows, drop a visible effect, or switch
        // parallax models mid-stride. These targets are bounded and reused.
        if(!light.prepare(plan,list,f,cache,use,scene,from,vb,staticBuffer,land,terrain.shader!=0))return false;
        waypoint.locate(combined,from,light,plan,list,land.package,cache);
        store(&pipe.c->phase,7);
        const Vec sky=skyColor(f);
        configureScene(combined,from,sky);
        runs.prepare(plan,list,src,repeated,land.replaced.data());
        const U visibleDraws=selectPasses(list,f.count);
        // CPU staging costs more than issuing the individual calls on
        // small scenes. Group only two full command windows or more.
        if(glGetError()!=GL_NO_ERROR)return false;
        const bool largeScene=visibleDraws>=2*DrawWindow::capacity;
        const U pressure=load(&pipe.c->pressure);
        const bool tight=pressure>=2;
        if(tight&&groupsVB)discardGroups();
        const bool grouped=largeScene&&!tight&&prepareGroups(list,f);
        if(groupSupport){glDisableVertexAttribArray(7);glVertexAttrib1f(7,0.f);}
        if(sparkProgram.shader&&waypoint.spot.opacity>0){
            if(glGetError()!=GL_NO_ERROR)return false;
            sparks.plan(waypoint.spot,w,h,combined,f,smooth.duration?U(f.time-priorTick):0);
        }else if(sparks.texture)sparks.destroy();
        auto clip=repairWorld(list,f);
        if(backdrop.update(pressure,background.available)&&scenery.fb)scenery.destroy();
        if(!background.match)scenery.ready=false;
        bool saveScenery=false;
        U cut=0;
        const bool cropped=!clip.full(w,h);
        relief.valid=false;
        auto depthMotion=[&]{
            if(fittedView(playable,w))return;
            if(travel.held)projectionFlow.build(relief,travel.step,travel.start,combined,depth.scene,w,h);
            else if(smooth.duration>0.f&&smooth.moving&&smooth.onFloor)
                projectionFlow.build(relief,smooth.camera,priorView,combined,depth.scene,w,h);
            // Creating the texture resets the page, including its step. Tag it
            // after allocation so the first stride in a new area can be held.
            relief.step=travel.stamp;
            relief.scale=travel.held?0.f:1.f;
        };
        U solidCount=0;
        bool programLoaded[3]{};
        Matrix transforms[InstanceRuns::limit];
        U calls=0,binds=0,uniforms=0;
        // Use the original triangle order, transforms and shared world depth.
        // Skinned vertices and attachments use the same material path as props.
        const auto& surface=regular;
        glDepthMask(GL_TRUE);
        glBindFramebuffer(GL_FRAMEBUFFER,layers.target);
        store(&pipe.c->stage,10000u);
        if(clip.empty()){
            store(&pipe.c->groundCalls,0);
        }else{
            if(cropped){
                glEnable(GL_SCISSOR_TEST);
                glScissor(clip.left,clip.bottom,clip.right-clip.left,clip.top-clip.bottom);
            }
            if(scenery.ready&&scenery.copy(layers.target,clip,true)){
                cut=background.cut;
                store(&pipe.c->groundCalls,0);
                store(&pipe.c->sceneryRestored,load(&pipe.c->sceneryRestored)+1);
            }else{
                saveScenery=backdrop.reserve(pressure)&&background.available&&!cropped&&
                             scenery.reserve(w,h,layers.target);
                glClearColor(sky.x,sky.y,sky.z,1);
                glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
                store(&pipe.c->stage,10001);
                land.viewport(w,h,clip.left,clip.bottom,clip.right,clip.top);
                if(terrain.shader&&!land.visible.empty()){
                    terrain.draw(land,cache,light,combined,from,sky);
                    glUseProgram(scene);
                }else land.draw(cache,surface.model,surface.material,surface.tint,surface.mask,surface.glow);
                store(&pipe.c->groundCalls,land.drawCalls);
            }
            glBindBuffer(GL_ARRAY_BUFFER,vb);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,vb);
            glEnable(GL_DEPTH_TEST);
            SceneBindings bindings;
            bindings.program=&surface;
            bindings.overlap=largeScene;
            for(U i=cut;i<f.count;i++){
                if(saveScenery&&i==background.cut){
                    if(scenery.copy(layers.target,clip,false))
                        store(&pipe.c->scenerySaved,load(&pipe.c->scenerySaved)+1);
                }
                const auto& m=list[i];
                const Piece& p=plan.items[i];
                if(!p.visible||p.cover||land.replaced[i])continue;
                if(!runs.size[i]||(grouped&&!groups.parts[i].count))continue;
                if(cropped&&!inside(i,clip,grouped))continue;
                Byte fast=surfacePass[i];
                if(fast!=bindings.fast){
                    const auto& special=fast==leafPass?leaves:solid;
                    if(fast&&!programLoaded[fast]){
                        special.select(light,combined,from,sky);
                        programLoaded[fast]=true;
                    }else glUseProgram(fast?special.shader:scene);
                    bindings.fast=fast;bindings.pose=nullptr;
                }
                if(fast)solidCount+=(grouped&&groups.parts[i].count>1)?groups.parts[i].count:runs.size[i];
                if(grouped&&groups.parts[i].count>1){
                    const auto& g=groups.parts[i];
                    Mesh total=m;
                    total.start=capacity+g.base;total.vertices=g.vertices;total.triangles=g.faces;
                    for(U k=0;k<g.count;++k)transforms[k]=list[i+k].model;
                    draw(total,p,bindings,11000u+i,g.count,transforms,true);
                }else if(runs.size[i]>1){
                    U count=runs.gather(list,i,transforms);
                    draw(m,p,bindings,11000u+i,count,transforms);
                }else draw(m,p,bindings,11000u+i);
            }
            if(bindings.fast){
                glUseProgram(scene);bindings.fast=generalPass;bindings.pose=nullptr;
            }
            for(U i=0;i<f.count;i++){
                const auto& p=plan.items[i];
                if(p.visible&&p.cover&&!land.replaced[i]&&(!cropped||clip.intersects(background.extent[i]))){
                    const Mesh& m=list[i];
                    U reduced=0;
                    if(plan.focused&&foreground.reduce(m,pool.at(src,m),from,plan.hero)){
                        if(foreground.keep.empty())continue;
                        // Keep earlier scene errors visible. A failed transient
                        // allocation must never submit a partially updated frame.
                        if(glGetError()!=GL_NO_ERROR)return false;
                        if(!coverIndices)glGenBuffers(1,&coverIndices);
                        if(!coverIndices)return false;
                        glBindBuffer(GL_ARRAY_BUFFER,coverIndices);
                        if(glGetError()!=GL_NO_ERROR)return false;
                        glBufferData(GL_ARRAY_BUFFER,GLsizeiptr(foreground.keep.size()*2),
                                     foreground.keep.data(),GL_STREAM_DRAW);
                        glBindBuffer(GL_ARRAY_BUFFER,bindings.buffer);
                        if(glGetError()!=GL_NO_ERROR)return false;
                        reduced=U(foreground.keep.size());
                    }
                    draw(m,p,bindings,31000u+i,1,nullptr,false,reduced);
                }
            }
            if(!sparks.valid)waypoint.paint(combined,f,scene);
            if(cropped)glDisable(GL_SCISSOR_TEST);
            cache.window.drain();
            calls+=bindings.calls;binds+=bindings.textureBinds;uniforms+=bindings.uniforms;
        }
        store(&pipe.c->instanced,runs.joined);
        store(&pipe.c->opaqueCount,solidCount);
        if(!plan.focused){
            store(&pipe.c->focusMiss,load(&pipe.c->focusMiss)+1);
            if(plan.focus.reason<Focus::Found){
                U* missed=&pipe.c->lostTarget[plan.focus.reason];
                store(missed,load(missed)+1);
            }
        }
        store(&pipe.c->drawnMeshes,calls);store(&pipe.c->boundTextures,binds);
        store(&pipe.c->changedUniforms,uniforms);
        glActiveTexture(GL_TEXTURE4);glBindTexture(GL_TEXTURE_2D,0);glActiveTexture(GL_TEXTURE0);
        store(&pipe.c->stage,41000);
        store(&pipe.c->playUs,U((nanos()-uploaded)/1000));
        glBindFramebuffer(GL_FRAMEBUFFER,0);
        glBindSampler(0,0);glBindSampler(1,0);glBindSampler(2,0);
        for(int i=0;i<4;i++)glDisableVertexAttribArray(i);
        glDisable(GL_BLEND);glDisable(GL_DEPTH_TEST);glDisable(GL_CULL_FACE);
        store(&pipe.c->phase,8);
        if(smooth.onRamp)store(&pipe.c->rampProbes,load(&pipe.c->rampProbes)+1);
        store(&pipe.c->skyTint,f.horizon);
        store(&pipe.c->ambiguities,load(&pipe.c->ambiguities)+smooth.guarded);
        store(&pipe.c->trackMatches,load(&pipe.c->trackMatches)+smooth.matches.total);
        store(&pipe.c->trackResumed,load(&pipe.c->trackResumed)+smooth.matches.resolved);
        store(&pipe.c->trackRedirected,load(&pipe.c->trackRedirected)+smooth.matches.changed);
        glBindBuffer(GL_ARRAY_BUFFER,0);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,0);
        U error=glGetError();
        if(error!=GL_NO_ERROR){background.reset();warning("Scene render failed",error);return false;}
        if(!sparks.copy(depth.scene,sparkProgram.pack,sparkProgram.origin,w,h)){background.reset();return false;}
        depthMotion();
        auto& metrics=*pipe.c;
        if(travelling){
            store(&metrics.travelViews,load(&metrics.travelViews)+1);
            store(&metrics.travelDepth,load(&metrics.travelDepth)+U(relief.valid));
            if(tight){
                store(&metrics.travelTight,load(&metrics.travelTight)+1);
                store(&metrics.travelTightDepth,load(&metrics.travelTightDepth)+U(relief.valid));
            }
        }
        store(&metrics.glowViews,load(&metrics.glowViews)+U(sparks.valid));
        return true;
    }
    void describe(Picture& p)const{
        const bool fitted=fittedView(playable,w);
        p.camera=fitted?Plane{}:smooth.camera;
        p.duration=smooth.duration;p.unfinished=0;
        p.pace={};p.sampled=smooth.tick;p.moving=!fitted&&smooth.moving;
        p.playable=playable;p.extension=extension;
        p.epoch=epoch;p.number=shown;p.hud=hud;
        p.timestamp=received;p.approved=approved;
    }
    void exchange(Picture& other){
        std::swap(other.world,layers);
        std::swap(other.relief,relief);
        std::swap(other.sparks,sparks);
        std::swap(other.gui,static_cast<HudTarget&>(panels));
    }
    void present(){
        Picture current;
        describe(current);
        current.world=layers;current.relief=relief;current.sparks=sparks;current.gui=panels;
        present(current,w,h,received);
    }
    bool present(const Picture& p,int width,int height,uint64_t start) const{
        const float amount=start?p.pace.fraction(p.duration,nanos()-start):0.f;
        composeLayers(p,width,height,amount);
        // Use the time actually drawn so the last animated frame reaches zero.
        return p.sparks.valid&&p.sparks.span>0.f&&amount>0.f;
    }
    void drawBackdrop(GLuint world,const ReliefField& field,
                      const Plane& camera,int width,int height,float amount,
                      float center,float sides,float corners)const{
        if(field.valid&&field.scale>0.f&&amount>0.f){
            projectionFlow.present(field,camera,world,amount,center,sides,corners);
        }else{
            glUseProgram(compose);
            glUniformMatrix3fv(warp,1,GL_FALSE,camera.a);
            glUniform1f(prior,amount);
            glUniform3f(rail,center,sides,corners);
            glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,world);
            glDrawArrays(GL_TRIANGLES,0,3);
        }
    }
    void composeLayers(const Picture& p,int width,int height,float amount) const{
        glBindFramebuffer(GL_FRAMEBUFFER,0);
        glViewport(0,0,width,height);
        const float center=std::min(.99f,p.playable);
        const bool fitted=fittedView(p.playable,width);
        const float sides=fitted?0.f:.91f-.56f*p.extension;
        const float corners=fitted?0.f:.76f-.40f*p.extension;
        // Keep the effect clock running, but never deform a completed frame.
        const auto camera=fitted?Plane{}:p.cameraAt(amount);
        drawBackdrop(p.world.tex,p.relief,camera,width,height,fitted?0.f:amount,center,sides,corners);
        if(pipe.c&&p.relief.valid&&p.relief.scale>0.f&&amount>0.f)
            store(&pipe.c->reliefFrames,load(&pipe.c->reliefFrames)+1);
        if(pipe.c&&amount>0.f&&p.moving&&(std::abs(p.camera.a[6])+std::abs(p.camera.a[7])>.004f)){
            auto& metrics=*pipe.c;
            store(&metrics.presentTravel,load(&metrics.presentTravel)+1);
            store(&metrics.presentDepth,load(&metrics.presentDepth)+U(p.relief.valid&&p.relief.scale>0.f));
            if(p.relief.step!=p.sampled){
                store(&metrics.heldViews,load(&metrics.heldViews)+1);
                store(&metrics.heldDepth,load(&metrics.heldDepth)+U(p.relief.valid&&p.relief.scale>0.f));
            }
        }
        if(p.sparks.valid){
            sparkProgram.present(p.sparks,p.relief,camera,p.world.tex,width,height,amount,center,sides,corners);
            if(pipe.c){
                store(&pipe.c->glowTime,U(p.sparks.time(amount)*1000.f+.5f)%60000);
                store(&pipe.c->glowFrames,load(&pipe.c->glowFrames)+1);
            }
        }
        p.gui.draw(width,height,panels.compose,reading.load(std::memory_order_relaxed));
    }
    bool produce(bool direct){
        if(!good||w<=0||h<=0)return false;
        Control& c=*pipe.c;
        U active=load(&c.epoch);
        if(epoch!=active)reset(active);
        uint64_t now=nanos();
        if(active){
            auto* next=pipe.latest(active,last);
            if(next){
                Frame f;
                std::memcpy(&f,next,sizeof(f));
                last=f.number;
                bool prepared=(f.mode&(NativeWorld|NativeMaterials))==0;
#ifdef MOBILE_PREPARE_WORLD
                // This slot is exclusively held until pipe.release().
                if(!prepared&&(f.mode&NativeWorld)&&valid(f,epoch))
                    prepared=MOBILE_PREPARE_WORLD(at(pipe.data,pipe.index),f,c);
#endif
                bool ok=prepared&&ingest(next,f);
                if(!ok){background.reset();scenery.ready=false;glDisable(GL_SCISSOR_TEST);}
                uint64_t uiStart=nanos();
                store(&c.phase,9);
                bool layered=ok&&panels.paint(next,f,pipe,cache,vb,w,h,reading.load(std::memory_order_relaxed));
                if(ok)panels.visible=layered;
#ifdef WORLD3D_HUD_OBSERVER
                if(layered)WORLD3D_HUD_OBSERVER(c,f,panels);
#endif
                store(&c.hudCopied,layered?panels.copied:0u);
                store(&c.hudReused,layered?panels.reused:0u);
                retireImages(c);
                if(direct)store(&c.uiAccepted,layered?epoch:0);
                store(&c.hudCost,U((nanos()-uiStart)/1000));
                store(&c.nativeSubmitUs,U((nanos()-now)/1000));
                if(ok)store(&c.nativeFrames,load(&c.nativeFrames)+1);
                store(&c.status,(cache.used/MiB)<<24|(cache.originals.ambiguous&255)<<16|(cache.originals.promoted&65535));
                pipe.release();
                store(&c.phase,ok?10:11);
                if(ok&&pipe.readyFor(epoch)){
                    ++approved;failures=0;now=nanos();
                    interval=received&&now>received?U(std::min<uint64_t>(now-received,600000000)):0;
                    received=now;shown=f.number;hud=f.hud;
                    drawable=true;
                    return true;
                }else {
                    ++failures;smooth.epoch=0;
                    if(bridgeIncompleteFrame(!direct,drawable,f.count!=0&&pipe.readyFor(epoch),
                                             failures,nanos()-received))return false;
                    approved=0;
                    if(failures>=2||f.count==0)drawable=false;
                }
            }
        }
        return false;
    }
    int tick(){
        if(!good||w<=0||h<=0)return 0;
        Control& c=*pipe.c;
        store(&c.heartbeat,load(&c.heartbeat)+1);
        produce(true);
        U active=load(&c.epoch);
        uint64_t now=nanos();
        if(!active||!drawable||!pipe.readyFor(epoch)||now-received>1400000000){
            store(&c.accept,0);store(&c.uiAccepted,0);
            glBindFramebuffer(GL_FRAMEBUFFER,0);
            glClearColor(0,0,0,0);glClear(GL_COLOR_BUFFER_BIT);
            return 0;
        }
        present();
        if(approved>=2)store(&c.accept,epoch);
        return (!panels.visible&&load(&c.blocking)==epoch&&hud)?int(hud):0;
    }
};
} // namespace world3d
