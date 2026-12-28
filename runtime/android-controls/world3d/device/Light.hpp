#pragma once
#include "Gles.hpp"
#include "Plan.hpp"
#include "LampContact.hpp"
#include "GroundShadow.hpp"

namespace world3d {
// Static occluders and light colours come from the current connected zone.
// No location names or fixed world coordinates are needed. HUD is a later pass.
struct WorldLight {
    struct Spot {
        Vec position,color;
        float range=0,rank=0;
        U image=0;
    };
    static constexpr int limit=3;
    Spot spots[limit]{};
    GroundShadow floor;
    GLuint caster=0,depth=0,buffer=0;
    GLint matrix=-1,focus=-1,world=-1,point=-1,colour=-1;
    U epoch=0,drawn=0;
    Vec center;
    static constexpr int size=1024;
    bool init(AAssetManager* mgr,GLuint scene){
        caster=program(mgr,"world3d/sun.vert","world3d/sun.frag");
        if(!caster)return false;
        focus=glGetUniformLocation(caster,"origin");
        matrix=glGetUniformLocation(caster,"model");
        glUseProgram(caster);
        glUniform1i(glGetUniformLocation(caster,"diffuse"),0);
        glGenTextures(1,&depth);
        glBindTexture(GL_TEXTURE_2D,depth);
        glTexStorage2D(GL_TEXTURE_2D,1,GL_DEPTH_COMPONENT16,size,size);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_COMPARE_MODE,GL_COMPARE_REF_TO_TEXTURE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_COMPARE_FUNC,GL_LEQUAL);
        glGenFramebuffers(1,&buffer);
        glBindFramebuffer(GL_FRAMEBUFFER,buffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_TEXTURE_2D,depth,0);
        GLenum none=GL_NONE;
        glDrawBuffers(1,&none);glReadBuffer(GL_NONE);
        bool complete=glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE;
        glBindFramebuffer(GL_FRAMEBUFFER,0);
        floor.init(mgr);
        glUseProgram(scene);
        glUniform1i(glGetUniformLocation(scene,"sunlight"),3);
        world=glGetUniformLocation(scene,"sunOrigin");
        point=glGetUniformLocation(scene,"lamps[0]");
        colour=glGetUniformLocation(scene,"radiance[0]");
        return complete&&glGetError()==GL_NO_ERROR;
    }
    void reset(){epoch=drawn=0;floor.valid=false;}
    void destroy(){
        floor.destroy();
        glDeleteTextures(1,&depth);
        glDeleteFramebuffers(1,&buffer);
        glDeleteProgram(caster);
        depth=buffer=caster=0;
        reset();
    }
    void gather(const Plan& plan,const Mesh* meshes,const ImageCache& cache,Vec anchor){
        for(auto& spot:spots)spot={};
        for(size_t j=0;j<plan.items.size();j++){
            auto& p=plan.items[j];
            if(!p.visible||p.actor||meshes[j].source!=0)continue;
            U image=meshes[j].material;
            auto& t=cache.entries[image];
            if(!t.light)continue;
            Vec span=p.bounds.size();
            float extent=std::max({span.x,span.y,span.z});
            if(extent<2||extent>100)continue;
            Vec c{t.radiance[0],t.radiance[1],t.radiance[2]};
            if(c.length2()<.1f)continue;
            Vec v=p.bounds.center();
            bool tall=span.z>26.f&&span.z>std::max(span.x,span.y);
            // The illuminated foot of a large floating object casts light
            // on the floor; very tall shafts should not light the ceiling.
            if(tall)v.z=p.bounds.lo.z+1.5f;
            float radius=std::clamp(extent*.85f+9.f,11.f,tall?31.f:27.f);
            float score=radius*radius/((v-anchor).length2()+450.f);
            Spot* candidate=&spots[0];
            for(auto& s:spots){
                if(s.image==image&&(s.position-v).length2()<radius*radius){
                    candidate=&s;break;
                }
                if(s.rank<candidate->rank)candidate=&s;
            }
            if(score>candidate->rank)*candidate={v,c,radius,score,image};
        }
        for(auto& spot:spots)if(spot.range>27.f)
            spot.position=LampContact::resolve(spot.position,spot.range,spot.image,plan.items,meshes);
        apply(point,colour);
    }
    void apply(GLint target,GLint tint)const{
        float centers[4*limit]{},intensities[3*limit]{};
        for(int i=0;i<limit;++i){
            auto& s=spots[i];
            if(!s.image)continue;
            centers[4*i]=s.position.x;centers[4*i+1]=s.position.y;
            centers[4*i+2]=s.position.z;centers[4*i+3]=1.f/s.range;
            float weight=s.range>27.f?.49f:.26f;
            intensities[3*i]=s.color.x*weight;
            intensities[3*i+1]=s.color.y*weight;
            intensities[3*i+2]=s.color.z*weight;
        }
        glUniform4fv(target,limit,centers);
        glUniform3fv(tint,limit,intensities);
    }
    // A cached depth map projects the actual static meshes. Reuse it while
    // standing still. The marks move with the ground, never with the display.
    bool prepare(const Plan& plan,const Mesh* meshes,const Frame& f,const ImageCache& cache,
                 const GLuint* use,GLuint scene,Vec eye,GLuint stream,GLuint bank,const GroundLayer& layer,bool allow){
        if(!allow&&floor.target){floor.release();drawn=0;epoch=0;}
        Vec anchor=plan.focused?plan.hero:eye;
        Vec d=anchor-center;
        // The streaming terrain can become visible just after a light
        // refresh. Give the first authenticated frame the same shadows as
        // subsequent frames, including a stationary camera after travel.
        bool firstFloor=allow&&floor.shader&&!floor.disabled&&!floor.valid&&layer.hasReceivers();
        if(firstFloor||!epoch||f.epoch!=epoch||d.length2()>36.f*36.f||
                (d.length2()>11.f*11.f&&U(f.time-drawn)>500)||U(f.time-drawn)>2200){
            epoch=f.epoch;center=anchor;drawn=f.time;
            glBindFramebuffer(GL_FRAMEBUFFER,buffer);
            glViewport(0,0,size,size);
            glDisable(GL_CULL_FACE);glDisable(GL_BLEND);glDisable(GL_SCISSOR_TEST);
            glDepthMask(GL_TRUE);glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LEQUAL);
            glClearDepthf(1);glClear(GL_DEPTH_BUFFER_BIT);
            glUseProgram(caster);
            glUniform3f(focus,center.x,center.y,center.z);
            glActiveTexture(GL_TEXTURE0);
            glBindSampler(0,cache.samplers[0]);
            glEnableVertexAttribArray(0);glEnableVertexAttribArray(3);
            U draws=0;
            GLuint buffer=0;
            for(size_t j=0;j<plan.items.size();++j){
                const auto& p=plan.items[j];
                const auto& m=meshes[j];
                if(!p.visible||p.actor||p.cover||m.source||!m.material||
                   m.fvf!=0x112||(m.flags&(Blend|Add|NoDepth)))continue;
                Vec extent=p.bounds.size();
                if(extent.z<1.6f||extent.z>200.f||extent.x>215.f||extent.y>215.f)continue;
                Vec rel=p.bounds.center()-center;
                if(std::abs(rel.x)>218.f||std::abs(rel.y)>218.f||rel.z< -64.f)continue;
                glUniformMatrix4fv(matrix,1,GL_FALSE,m.model.a);
                glBindTexture(GL_TEXTURE_2D,use[m.material]);
                GLuint next=m.start<capacity?stream:bank;
                if(buffer!=next){
                    glBindBuffer(GL_ARRAY_BUFFER,next);
                    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,next);
                    buffer=next;
                }
                uintptr_t first=gpuOffset(m,0);
                glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,32,reinterpret_cast<const void*>(first));
                glVertexAttribPointer(3,2,GL_FLOAT,GL_FALSE,32,reinterpret_cast<const void*>(first+24));
                glDrawRangeElements(GL_TRIANGLES,0,m.vertices-1,GLsizei(m.triangles*3),GL_UNSIGNED_SHORT,
                        reinterpret_cast<const void*>(first+32*m.vertices));
                cache.submit(++draws);
            }
            glDisableVertexAttribArray(3);glDisableVertexAttribArray(0);
            glBindFramebuffer(GL_FRAMEBUFFER,0);
            if(glGetError()!=GL_NO_ERROR)return false;
            if(allow)floor.project(layer,cache,center,depth);
        }
        glUseProgram(scene);
        glActiveTexture(GL_TEXTURE3);glBindSampler(3,0);
        glBindTexture(GL_TEXTURE_2D,depth);
        glActiveTexture(GL_TEXTURE0);
        glUniform3f(world,center.x,center.y,center.z);
        gather(plan,meshes,cache,anchor);
        return true;
    }
};
} // namespace world3d
