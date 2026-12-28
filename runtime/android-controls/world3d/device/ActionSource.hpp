#pragma once
#include "ActionBook.hpp"
#include "SkinCatalog.hpp"
#include <utility>

namespace world3d {
// Decode locally installed character controllers. Release compressed
// bytes, unused tracks and the helper meshes before publishing the book.
struct ActionSource {
    using Reader=StaticModel::Reader;
    using Book=ActionBook;
    using Bone=Book::Bone;
    struct Curve {
        const Byte* at=nullptr;
        U count=0,ticks=0;
        // A terminal duplicate occurs in legacy controllers. Ignore the
        // duplicate, and only accept finite, increasing integral time keys.
        bool timing(U width){
            if(!count)return true;
            if(!at||count>1025)return false;
            // Single-value helper tracks have no playable clock. Some
            // encoders put a sentinel in the otherwise unused time field.
            if(count==1&&std::isfinite(real(at))){ticks=1;return true;}
            if(real(at)!=0)return false;
            if(count>1&&real(at+(count-1)*width)==real(at+(count-2)*width))--count;
            float last=0;
            for(U k=1;k<count;k++){
                float tick=real(at+k*width);
                if(!(tick>last&&tick<=1023.f&&tick==std::floor(tick)))return false;
                last=tick;
            }
            ticks=U(last)+1;
            return true;
        }
        // Dense tracks take a direct lookup. In a sparse controller the
        // last key holds until the longest channel reaches its last tick.
        const Byte* sample(U i,U width,float& t)const{
            t=0;
            if(i>=ticks-1)return at+(count-1)*width;
            if(count==ticks)return at+i*width;
            U lo=0,hi=count-1;
            while(hi>lo+1){
                U mid=(hi+lo)/2;
                if(real(at+width*mid)<=i)lo=mid;
                else hi=mid;
            }
            const auto* key=at+lo*width;
            t=(float(i)-real(key))/(real(key+width)-real(key));
            return key;
        }
    };
    struct Channel {U code;Curve pos,rot,scale;};
    struct Node {
        U parent;
        int slot=-1;
        bool used=false;
        std::vector<Channel> channels;
        Bone rest{};
        bool haveRest=false;
        U id=0,controller=0;
        bool leaf=true,effect=false;
    };
    struct Creature {
        SkinIndex geometry;
        SkinCatalog catalog{geometry};
        std::vector<U> slots;
        std::vector<Book::Attachment> props;
        std::vector<Book::Tip> tips;
        Creature(){catalog.palette=&slots;catalog.tips=&tips;}
    };
    Creature* creature=nullptr;
    static constexpr U limit=384;
    std::vector<Node> nodes;
    U words=0;
    static float real(const Byte* src){
        float v;
        std::memcpy(&v,src,sizeof(v));
        return v;
    }
    static bool kind(Reader& r,U tag,const char* name){
        auto v=r.take(1);
        if(!v)return false;
        if((*v==43||*v==44)&&r.available>=4&&value32(r.ptr)==tag){r.take(4);return true;}
        return r.text()==name;
    }
    static bool curve(Reader& r,Curve& track,bool rotation){
        if(rotation?!kind(r,0xd50f3ddf,"LinearQuatController"):
                    !kind(r,0xe924a38a,"LinearVector3Controller"))return false;
        if(!r.take(7))return false;
        track.count=r.word();
        if(track.count>1025)return false;
        U width=rotation?20u:16u;
        track.at=r.take(track.count*width);
        return r.good&&track.timing(width);
    }
    bool channels(Reader& r,Node& node){
        // Some equipment sockets reference a controller already read
        // from the same package entry. Only accept one preceding owner.
        if(r.available>=5&&*r.ptr==2&&std::memcmp(r.ptr+1,"DFC",3)){
            r.take(1);
            U id=r.word();
            const Node* match=nullptr;
            for(const auto& n:nodes)if(id&&n.controller==id){
                if(match)return false;
                match=&n;
            }
            if(!match||match->channels.empty()||words+match->channels.size()>24576)return false;
            node.channels=match->channels;
            words+=U(node.channels.size());
            return true;
        }
        if(!kind(r,0x45da636d,"DFC3DAnimationController"))return false;
        node.controller=r.word();
        U count=r.word();
        if(!r.good||count>256||count+words>24576)return false;
        words+=count;
        node.channels.reserve(count);
        for(U j=0;j<count;j++){
            Channel c{};c.code=r.word();
            if(j&&c.code<=node.channels.back().code)return false;
            if(!kind(r,0xd90ccf42,"DFC3DAnimationChannel")||!r.take(4)||
               !curve(r,c.pos,false)||!curve(r,c.rot,true)||!curve(r,c.scale,false))return false;
            if(!r.available)return false;
            const Byte revision=*r.ptr;
            if(!kind(r,0x0070214f,"DFC3DEventController")||!r.take(10))return false;
            U countEvents=r.word();
            if(countEvents>1024||!r.take(countEvents*SkinMotion::eventBytes(revision)))return false;
            node.channels.push_back(c);
        }
        return true;
    }
    bool skipStatic(Reader& r,U parent){
        // Untextured helper meshes (including footprints and bone
        // guides) have uninitialised UV data in several package revisions.
        bool visible=r.available>=4&&value32(r.ptr)!=0&&nodes.back().channels.empty();
        if(!SkinCatalog::strings(r))return false;
        U n=r.word(),fields=r.word();
        if(!n||n>65535||!(fields&1)||fields>15)return false;
        U stride=12+((fields&2)?12:0)+((fields&4)?4:0)+((fields&8)?8:0);
        auto* vertices=r.take(stride*n);
        if(!vertices)return false;
        if(visible&&creature&&parent<nodes.size()&&nodes[parent].id&&(fields&8)&&n>=3){
            // Distinguish an actual handheld or cart mesh from invisible
            // dummy pivots in the same model. Match the complete UV stream.
            auto* uv=vertices+stride*n-8*n;
            U hash=2166136261u;
            bool mapped=false;
            for(U k=0;k<n;k++){
                hash=SkinIndex::signedUV(hash,uv+8*k);
                float u=real(uv+8*k),v=real(uv+8*k+4);
                if(!(std::abs(u)<65536&&std::abs(v)<65536)){mapped=false;break;}
                mapped|=std::abs(u-real(uv))>.0001f||std::abs(v-real(uv+4))>.0001f;
            }
            if(mapped)creature->props.push_back({n,hash,nodes[parent].id});
        }
        U indices=r.word();
        if(indices>196605||!r.take(indices*2))return false;
        U spans=r.word();
        return spans<=2048&&r.take(spans*20+40);
    }
    static bool same(const Curve& a,const Curve& b,U width){
        return a.count==b.count&&a.ticks==b.ticks&&(!a.count||
            (a.at&&b.at&&a.count<=1025&&!std::memcmp(a.at,b.at,size_t(width)*a.count)));
    }
    // A second controller may supply moves absent from the first one.
    // Accept a repeated action only when all its transforms are identical.
    static bool combine(Node& node,const Node& extra){
        if(node.channels.size()>256||extra.channels.size()>256)return false;
        std::vector<Channel> merged;
        auto& a=node.channels;auto& b=extra.channels;
        merged.reserve(a.size()+b.size());
        for(size_t i=0,j=0;i<a.size()||j<b.size();){
            if(j==b.size()||(i<a.size()&&a[i].code<b[j].code))merged.push_back(a[i++]);
            else if(i==a.size()||b[j].code<a[i].code)merged.push_back(b[j++]);
            else {
                if(!same(a[i].pos,b[j].pos,16)||!same(a[i].rot,b[j].rot,20)||
                   !same(a[i].scale,b[j].scale,16))return false;
                merged.push_back(a[i++]);++j;
            }
        }
        if(merged.size()>256)return false;
        // The aggregate is not addressable via either input identifier.
        node.controller=0;
        a.swap(merged);
        return true;
    }
    // Effect records are not articulated bones. Only advance through
    // supported layouts in full, without scanning payloads for node names.
    static bool particle(Reader& r,U revision){
        r.word();r.text();
        U parts=r.word();
        if(!r.good||parts>32)return false;
        if(revision==33){
            if(parts||!r.take(72)||r.text().empty()||!r.take(7))return false;
            auto curves=[&](U count){
                for(U k=0;k<count;k++){
                    U pairs=r.word();
                    if(pairs>1024||!r.take(size_t(pairs)*8))return false;
                }
                return r.good;
            };
            // Emission curves, origin, colour and velocity curves, tail.
            return curves(7)&&r.take(16)&&curves(15)&&r.take(4)&&curves(1)&&r.take(9)&&curves(1);
        }
        if(revision!=34&&revision!=20&&revision!=1)return false;
        for(U j=0;j<parts;j++){
            if(!r.available||*r.ptr!=revision)return false;
            auto name=r.kind();
            r.word();r.text();
            if(r.word()!=0||!r.good)return false;
            if(name=="AgeStitch"){
                if(!r.take(49)||r.text().empty()||!r.take(3))return false;
            }else{
                U size=(name=="SphereEmitter"?124:(name=="PointAcceleration"?88:
                       (name=="TargetColor"||name=="TargetSize"||name=="Acceleration"?80:0)));
                if(!size||!r.take(size))return false;
            }
        }
        return r.take(72)&&!r.text().empty()&&r.take(9);
    }
    bool read(Reader& r,U parent=0,U depth=0){
        if(depth>32||nodes.size()>=limit)return false;
        U revision=r.available?*r.ptr:0;
        auto type=r.kind();
        if(depth&&creature&&((revision==33&&type=="AdvParticleSystem")||((revision==34||revision==20||revision==1)&&type=="ParticleSystem")))
            return particle(r,revision);
        bool skinned=creature&&type=="DFC3DSkinMeshNode";
        if((type!="DFC3DNode"&&type!="DFC3DStaticMeshNode"&&!skinned)||!r.take(4))return false;
        auto name=r.text();U children=r.word(),index=U(nodes.size());
        if(!r.good||children>=limit-index)return false;
        nodes.push_back(Node{parent,-1,false,{}});
        nodes[index].effect=(parent<index&&nodes[parent].effect)||SkinCatalog::has(name,"Muzzle Flash")||
                            SkinCatalog::has(name,"DummyMuzzleFlash");
        if(type=="DFC3DNode"){
            if(creature)nodes[index].id=SkinCatalog::jointName(name);
            else nodes[index].slot=Book::slot(name);
        }
        for(U n=0;n<children;n++)if(!read(r,index,depth+1))return false;
        if(!r.take(4))return false;
        const Byte* initial=r.take(64);
        U animated=r.word();
        if(!r.good||(animated>1&&(!creature||animated!=2||type!="DFC3DNode")))return false;
        if(!index){
            if(animated||type!="DFC3DNode"||(!creature&&name!="Root"))return false;
            // Actors have different root names, common scale and world yaw.
            // Registration solves these using the observed body, once.
            if(creature){
                for(U k=0;k<6;k++)if(!(std::abs(real(initial+k*4))<3600.f))return false;
                float scale=real(initial+24);
                if(real(initial+12)||real(initial+16)||!(scale>=.2f&&scale<=4.f)||
                   real(initial+28)!=scale||real(initial+32)!=scale)return false;
            }else for(U k=0;k<9;k++)if(real(initial+4*k)!=(k<6?0.f:1.f))return false;
        }
        // The shield socket inherits the forearm, but several clips
        // supply no local curve. Its initial rotation is XYZ in degrees.
        if(nodes[index].slot==Book::Shield||(creature&&type=="DFC3DNode"&&
            real(initial+24)==1.f&&real(initial+28)==1.f&&real(initial+32)==1.f)){
            for(U k=0;k<6;k++)if(!(std::abs(real(initial+4*k))<3600.f))return false;
            for(U k=6;k<=8;k++)if(real(initial+4*k)!=1.f)return false;
            auto& base=nodes[index].rest;
            base.at={real(initial),real(initial+4),real(initial+8)};
            constexpr float rad=3.14159265359f/360.f;
            float x=real(initial+12)*rad,y=real(initial+16)*rad,z=real(initial+20)*rad;
            using Q=Book::Quat;
            base.q=Q{0,0,std::sin(z),std::cos(z)}*Q{0,std::sin(y),0,std::cos(y)}*
                   Q{std::sin(x),0,0,std::cos(x)};
            if(!base.q.unit())return false;
            nodes[index].haveRest=true;
        }
        if(animated&&!channels(r,nodes[index]))return false;
        if(animated==2){
            Node extra{};
            if(!channels(r,extra)||!combine(nodes[index],extra))return false;
        }
        if(skinned){
            // Short-lived projectile effects have deliberately singular
            // scales and their own clocks. They still use the submitted
            // material, and never drive the skeleton of the actor.
            if(nodes[index].effect){
                SkinIndex effect;
                SkinCatalog discard{effect};
                return discard.mesh(r,true,{Skin::Actor,Skin::Gear});
            }
            return creature->catalog.mesh(r,true,{Skin::Actor,Skin::Main});
        }
        return type=="DFC3DNode"||skipStatic(r,nodes[index].effect?limit:parent);
    }
    static bool local(const Channel& c,U i,Bone& value,bool leaf){
        if(!c.pos.count||!c.rot.count)return false;
        auto point=[](const Byte* p){return Vec{real(p+4),real(p+8),real(p+12)};};
        auto inverse=[](const Byte* p){return Book::Quat{-real(p+4),-real(p+8),-real(p+12),real(p+16)};};
        float f;
        auto* t=c.pos.sample(i,16,f);
        value.at=point(t);
        if(f)value.at=value.at+(point(t+16)-value.at)*f;
        auto* q=c.rot.sample(i,20,f);
        value.q=inverse(q);
        if(!(value.at.length2()<16384.f&&std::abs(value.q.dot(value.q)-1)<.0002f))return false;
        if(f){
            auto next=inverse(q+20);
            if(!(std::abs(next.dot(next)-1)<.0002f))return false;
            value.q=value.q.blend(next,f);
        }
        if(c.scale.count){
            auto* s=c.scale.sample(i,16,f);
            // Constant scales cancel in the map between two observations.
            // A non-uniform end scale must never propagate to children.
            float size=real(s+4);
            if(!(size>=.01f&&size<=64.f))return false;
            for(U j=2;j<=3;j++){
                float other=real(s+4*j);
                if(leaf&&other>=.01f&&other<=64.f&&other==real(c.scale.at+4*j))continue;
                if(!(std::abs(other-size)<.0001f*size))return false;
            }
            value.unitScale=size;
        }
        return true;
    }
    static bool cyclic(Book::Sample a,Book::Sample b,U width){
        for(U k=0;k<std::min(U(Book::Head)+1,width);k++){
            auto p=a[k].read(),q=b[k].read();
            if((p.at-q.at).length2()>.09f||std::abs(p.q.dot(q.q))<.988f)return false;
        }
        return true;
    }
    bool assemble(Book& result){
        if(creature){
            auto& palette=creature->slots;
            if(palette.size()<5||palette.size()>Book::limit)return false;
            for(auto& p:creature->props){
                // Optional shapes must not shadow one another or rule out
                // a body clip when they expand or disappear independently.
                const Node* mount=nullptr;
                for(auto& node:nodes)if(node.id==p.slot){
                    if(mount){mount=nullptr;break;}
                    mount=&node;
                }
                if(!mount){p.slot=0;continue;}
                bool rigid=true;
                for(const auto& c:mount->channels)if(c.scale.count){
                    auto* start=c.scale.at;
                    for(U k=1;rigid&&k<c.scale.count;k++)
                        for(U a=4;a<=12;a+=4)
                            if(!(std::abs(real(start+16*k+a)-real(start+a))<.0001f))rigid=false;
                }
                if(!rigid){p.slot=0;continue;}
                auto where=std::find(palette.begin(),palette.end(),p.slot);
                auto at=U(where-palette.begin());
                if(at>=Book::limit){p.slot=0;continue;}
                if(where==palette.end())palette.push_back(p.slot);
                p.slot=at+1;
            }
            for(auto& n:nodes)if(n.id){
                auto where=std::find(palette.begin(),palette.end(),n.id);
                if(where!=palette.end())n.slot=int(where-palette.begin());
            }
        }
        Book::Mask mask;
        for(U i=U(nodes.size());i>1;){
            auto& node=nodes[--i];
            if(node.slot>=0){
                if(U(node.slot)>=Book::limit||mask[node.slot])return false;
                mask[node.slot]=true;node.used=true;
            }
            if(node.used){nodes[node.parent].used=true;nodes[node.parent].leaf=false;}
        }
        if(nodes.size()<2)return false;
        if(creature){
            if(mask.count()!=creature->slots.size())return false;
        }else if((mask&Book::Mask(Book::required))!=Book::Mask(Book::required))return false;
        U clock=1;
        if(creature)for(U j=1;j<nodes.size();j++)if(nodes[j].used&&!nodes[j].channels.empty()){
            clock=j;break;
        }
        auto& root=nodes[clock].channels;
        U total=0;
        std::vector<U> spans;
        spans.reserve(root.size());
        for(const auto& track:root){
            U n=0;
            for(U k=1;k<nodes.size();k++)if(nodes[k].used){
                const auto& group=nodes[k].channels;
                auto it=std::lower_bound(group.begin(),group.end(),track.code,[](auto& row,U id){return row.code<id;});
                if(it!=group.end()&&it->code==track.code)
                    n=std::max({n,it->pos.ticks,it->rot.ticks,it->scale.ticks});
            }
            if(n>1024||total+n>Book::frameLimit)return false;
            total+=n;
            spans.push_back(n);
        }
        if(!total)return false;
        // A missing child curve disqualifies this one action, never a
        // neighbouring record. Do not retain references into package data.
        Book out;
        out.joints=mask;
        if(creature)out.samples.width=U(creature->slots.size());
        out.samples.reserve(total);
        std::vector<const Channel*> channels(nodes.size());
        std::vector<Bone> world(nodes.size());
        std::vector<float> scales(nodes.size());
        for(size_t a=0;a<root.size();++a){
            const auto& main=root[a];
            U n=spans[a];
            if(n<3)continue;
            bool ok=true;
            for(U j=1;j<nodes.size();j++)if(nodes[j].used){
                const auto& group=nodes[j].channels;
                auto it=std::lower_bound(group.begin(),group.end(),main.code,[](auto& row,U id){return row.code<id;});
                if(it==group.end()||it->code!=main.code){
                    if(!nodes[j].haveRest||(!creature&&nodes[j].slot!=Book::Shield)){ok=false;break;}
                    channels[j]=nullptr;continue;
                }
                if(!it->pos.count||!it->rot.count){ok=false;break;}
                channels[j]=&*it;
            }
            if(!ok)continue;
            U start=U(out.samples.size());
            for(U k=0;k<n&&ok;k++){
                auto* frame=out.samples.append();
                for(U j=1;j<nodes.size();j++)if(nodes[j].used){
                    const auto& node=nodes[j];Bone p;
                    if(!channels[j])p=node.rest;
                    else if(!local(*channels[j],k,p,node.leaf)){ok=false;break;}
                    if(!k)scales[j]=p.unitScale;
                    if(!(std::abs(scales[j]-p.unitScale)<.0001f*scales[j])){ok=false;break;}
                    world[j]=world[node.parent]*p;
                    if(node.slot>=0&&!frame[node.slot].set(world[j])){ok=false;break;}
                }
            }
            if(!ok){out.samples.resize(start);continue;}
            out.actions.push_back({main.code,start,n,cyclic(out.samples[start],out.samples[U(out.samples.size())-1],out.samples.width)});
        }
        if(out.actions.empty())return false;
        if(creature){
            auto& g=creature->geometry;
            g.seal();
            if(g.list.empty()||g.bindings.empty()||g.joints.empty())return false;
            out.geometry=std::move(g);
            out.tips=std::move(creature->tips);
            for(auto& prop:creature->props)if(prop.slot)out.props.push_back(prop);
        }
        result=std::move(out);
        return true;
    }
    bool decode(const std::vector<Byte>& bytes,Book& result){
        Reader r{bytes.data(),bytes.size()};
        nodes.clear();words=0;
        bool ok=!bytes.empty()&&bytes.size()<=16*MiB&&read(r)&&r.good&&!r.available&&assemble(result);
        nodes.clear();
        return ok;
    }
    static bool loadActor(Package& package,U resource,Book& result){
        if(!resource)return false;
        U row=package.find(Package::Models,resource);
        if(!row)return false;
        auto name=package.name(row);
        for(auto token:{"pvp","deathmatch","duel","arena"})
            if(SkinCatalog::has(name,token))return false;
        std::vector<Byte> bytes;
        if(!package.load(row,16*MiB,bytes))return false;
        Creature rig;
        ActionSource parser;
        parser.creature=&rig;
        return parser.decode(bytes,result);
    }
    static bool loadGroup(Package& package,const Skin::Sources& ids,Book& result){
        if(!ids[0])return false;
        Book group;
        size_t count=0;
        for(size_t i=0;i<ids.size();++i)if(ids[i]){
            if(i!=count||(i&&ids[i]<=ids[i-1]))return false;
            ++count;
        }
        group.alternatives.reserve(count-1);
        for(size_t i=0;i<count;i++){
            if(!loadActor(package,ids[i],i?group.alternatives.emplace_back():group))return false;
            if(group.bytes()>6u*MiB)return false;
        }
        result=std::move(group);
        return true;
    }
    static bool load(Package& package,Skin::Family family,Book& result){
        if(family!=Skin::HumanA&&family!=Skin::HumanB)return false;
        const char* name=family==Skin::HumanA?"Human_Female_Skeleton":"Imperial_Male_Skeleton_1";
        std::vector<Byte> bytes;
        U row=package.find(Package::Models,name);
        return package.load(row,16*MiB,bytes)&&ActionSource{}.decode(bytes,result);
    }
};
} // namespace world3d
