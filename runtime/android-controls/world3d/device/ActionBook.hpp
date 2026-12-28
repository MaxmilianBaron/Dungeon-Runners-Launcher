#pragma once
#include "SkinIndex.hpp"
#include <array>
#include <bitset>
#include <string_view>

namespace world3d {
// Immutable local animation keys. They can refine an observed pair of
// poses, but never start an action or advance the gameplay clock.
struct ActionBook {
    struct Source {
        virtual const ActionBook* request(const Skin&,bool load)=0;
    protected:
        ~Source()=default;
    };
    static constexpr U legCount=6,armCount=6,pins=legCount+armCount;
    enum Slot : U {
        ThighL,CalfL,FootL,ThighR,CalfR,FootR,
        UpperL,ForeL,HandL,UpperR,ForeR,HandR,
        Pelvis,Spine,Chest,Neck,Head,ClavicleL,ClavicleR,ToeL,ToeR,
        PadL,PadR,WristL,WristR,
        DigitL,DigitR=DigitL+9,Wrist2L=DigitR+9,Wrist2R,
        Wrist3L,Wrist3R,ClothL,ClothR,StrapL,StrapR,PlateL,PlateR,
        Left,Right,Shield,Count
    };
    static_assert(Wrist3L==45&&Left==53&&Count==56);
    static constexpr uint64_t required=((uint64_t(1)<<Wrist3L)-1)|
        (uint64_t(7)<<Left);
    // A vertex carries a one-based joint in the low seven bits of
    // (packed address - 1). Keep the 56 human joints at their original
    // offsets, but permit longer hierarchies on wings, tails and claws.
    static constexpr U limit=128;
    using Mask=std::bitset<limit>;
    Mask joints;
    static constexpr const char* names[Count]={
        "Bip01 L Thigh","Bip01 L Calf","Bip01 L Foot","Bip01 R Thigh","Bip01 R Calf","Bip01 R Foot",
        "Bip01 L UpperArm","Bip01 L Forearm","Bip01 L Hand","Bip01 R UpperArm","Bip01 R Forearm","Bip01 R Hand",
        "Bip01 Pelvis","Bip01 Spine","Bip01 Spine1","Bip01 Neck","Bip01 Head","Bip01 L Clavicle",
        "Bip01 R Clavicle","Bip01 L Toe0","Bip01 R Toe0","DummyShoulderPadLeft","DummyShoulderPadRight",
        "BoneForearmL01","BoneForearmR01",
        "Bip01 L Finger0","Bip01 L Finger01","Bip01 L Finger02","Bip01 L Finger1","Bip01 L Finger11",
        "Bip01 L Finger12","Bip01 L Finger2","Bip01 L Finger21","Bip01 L Finger22",
        "Bip01 R Finger0","Bip01 R Finger01","Bip01 R Finger02","Bip01 R Finger1","Bip01 R Finger11",
        "Bip01 R Finger12","Bip01 R Finger2","Bip01 R Finger21","Bip01 R Finger22",
        "BoneForearmL02","BoneForearmR02","Bone Wrist L 03","Bone Wrist R 03",
        "Bone Breast L 01","Bone Breast R 01","Bone Breast L 03","Bone Breast R 03",
        "Bone Pauldron L","Bone Pauldron R",
        "Dummy Weapon L","Dummy Weapon R","Dummy Shield L"
    };
    static int slot(std::string_view name){
        if(name=="Bone Shoulder L")return PadL;
        if(name=="Bone Shoulder R")return PadR;
        if(name=="Bone Wrist L 01")return WristL;
        if(name=="Bone Wrist R 01")return WristR;
        if(name=="Bone Wrist L 02")return Wrist2L;
        if(name=="Bone Wrist R 02")return Wrist2R;
        for(U j=0;j<Count;j++)if(names[j]==name)return int(j);
        return -1;
    }
    struct Quat {
        float x=0,y=0,z=0,w=1;
        float dot(Quat r)const{return x*r.x+y*r.y+z*r.z+w*r.w;}
        bool unit(){
            float d=dot(*this);
            if(!(d>.25f&&d<1.01f))return false;
            float k=1.f/std::sqrt(d);
            x*=k;y*=k;z*=k;w*=k;
            return true;
        }
        Quat inverse()const{return {-x,-y,-z,w};}
        Quat operator*(Quat r)const{
            return {w*r.x+x*r.w+y*r.z-z*r.y,w*r.y+y*r.w+z*r.x-x*r.z,
                    w*r.z+z*r.w+x*r.y-y*r.x,w*r.w-x*r.x-y*r.y-z*r.z};
        }
        Vec rotate(Vec p)const{
            Vec u{x,y,z},t=Joint::cross(u,p)*2;
            return p+t*w+Joint::cross(u,t);
        }
        Quat blend(Quat b,float t)const{
            float k=dot(b)<0?-t:t;
            Quat q{x*(1-t)+b.x*k,y*(1-t)+b.y*k,z*(1-t)+b.z*k,w*(1-t)+b.w*k};
            if(!q.unit())return *this;
            return q;
        }
    };
    struct Bone {
        Vec at;
        Quat q;
        float unitScale=1.f;
        Bone operator*(const Bone& b)const{return {at+q.rotate(b.at)*unitScale,q*b.q,unitScale*b.unitScale};}
        Bone blend(const Bone& b,float t)const{return {at+(b.at-at)*t,q.blend(b.q,t)};}
    };
    struct Key {
        int16_t px,py,pz,x,y,z,w;
        static int16_t fixed(float v){return int16_t(std::lround(v));}
        bool set(Bone b){
            if(!(b.at.length2()<127.f*127.f&&b.q.unit()))return false;
            px=fixed(b.at.x*256);py=fixed(b.at.y*256);pz=fixed(b.at.z*256);
            x=fixed(b.q.x*32767);y=fixed(b.q.y*32767);z=fixed(b.q.z*32767);w=fixed(b.q.w*32767);
            return true;
        }
        Vec center()const{return Vec{float(px),float(py),float(pz)}*(1.f/256);}
        Bone read()const{
            Quat q{x/32767.f,y/32767.f,z/32767.f,w/32767.f};
            q.unit();
            return {center(),q};
        }
    };
    static_assert(sizeof(Key)==14);
    using Sample=const Key*;
    // The width is fixed while decoding one resource. Rows are addressed
    // by offset so moving a complete book never invalidates its contents.
    struct Samples {
        U width=Count;
        std::vector<Key> keys;
        struct Rows {
            Sample start;
            U width;
            Sample operator[](size_t i)const{return start+i*width;}
        };
        size_t size()const{return keys.size()/width;}
        void reserve(U count){keys.reserve(size_t(width)*count);}
        void resize(U count){keys.resize(size_t(width)*count);}
        Key* append(){
            size_t end=keys.size();
            keys.resize(end+width);
            return keys.data()+end;
        }
        Rows from(U offset)const{return {keys.data()+size_t(offset)*width,width};}
        Sample operator[](U row)const{return from(row).start;}
    };
    struct Action {U code,first,length;bool loop;};
    struct Attachment {U count,texture,slot;};
    struct Tip { SkinIndex::Key shape; Vec offset; U bone,vertex; };
    std::vector<Tip> tips;
    std::vector<Attachment> props;
    // Keep distinct bindings, poses and attachments even for two actors
    // with an identical silhouette. Only the group root owns alternatives.
    std::vector<ActionBook> alternatives;
    const ActionBook& variant(size_t i)const{return i?alternatives[i-1]:*this;}
    SkinIndex geometry;
    U attachment(U count,U texture)const{
        U result=0;
        for(auto& p:props)if(count==p.count&&texture==p.texture){
            if(result&&result!=p.slot)return 0;
            result=p.slot;
        }
        return result;
    }
    bool creature()const{return !geometry.list.empty();}
    const Skin* shape(SkinIndex::Key key)const{
        auto& list=geometry.list;
        auto at=std::lower_bound(list.begin(),list.end(),key,[](const auto& entry,SkinIndex::Key k){return entry.key<k;});
        return at!=list.end()&&!(key<at->key)&&at->skin.binding?&at->skin:nullptr;
    }
    Samples samples;
    std::vector<Action> actions;
    static constexpr U frameLimit=7000;
    size_t bytes()const{
        size_t extra=alternatives.capacity()*sizeof(ActionBook);
        for(auto& a:alternatives)extra+=a.bytes();
        return extra+tips.capacity()*sizeof(Tip)+props.capacity()*sizeof(Attachment)+samples.keys.capacity()*sizeof(Key)+actions.capacity()*sizeof(Action)+
               geometry.list.capacity()*sizeof(SkinIndex::Entry)+geometry.joints.capacity()*sizeof(Joint)+
               geometry.bindings.capacity()*sizeof(SkinIndex::Binding);
    }
};
} // namespace world3d
