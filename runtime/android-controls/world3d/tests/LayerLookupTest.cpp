#include "../device/LayerLookup.hpp"
#include <cassert>
#include <cstdio>
#include <ctime>
using namespace world3d;

static LayerLookup previous(const std::vector<Illumination>& rows,U offset,U crc,U adler){
    LayerLookup result;
    for(U kind:{2u,0u}){
        const Illumination* expected=nullptr;
        for(const auto& row:rows){
            if((row.flags&~1u)!=kind)continue;
            if(offset?row.offset!=offset:(row.crc!=crc||row.adler!=adler))continue;
            if(expected&&expected->light!=row.light){expected=nullptr;break;}
            expected=&row;
        }
        result.selected[kind>>1]=expected;
    }
    return result;
}
static void check(const std::vector<Illumination>& rows,U offset,U crc,U adler){
    auto both=LayerLookup::find(rows,offset,crc,adler);
    auto old=previous(rows,offset,crc,adler);
    for(U kind:{2u,0u})assert(both.get(kind)==old.get(kind));
}
#ifdef __linux__
static volatile U sink;
static double bench(const std::vector<Illumination>& rows,decltype(&previous) fn){
    auto now=[](){timespec t{};clock_gettime(CLOCK_THREAD_CPUTIME_ID,&t);return t.tv_sec*1e9+t.tv_nsec;};
    double start=now();
    U sum=0;
    for(U n=0;n<512;n++)for(const auto& row:rows){
        auto pair=fn(rows,n&1?row.offset:0,row.crc,row.adler);
        for(U k:{2u,0u})if(auto* p=pair.get(k))sum+=p->light;
    }
    sink=sum;
    return (now()-start)/(512*rows.size());
}
#endif
int main(int argc,char** argv){
    std::vector<Illumination> rows;
    check(rows,0,0,0);
    if(argc==2){
        auto* f=std::fopen(argv[1],"rb");
        assert(f);
        Illumination row{};
        while(std::fread(&row,sizeof(row),1,f)==1)rows.push_back(row);
        assert(!rows.empty()&&std::feof(f)&&std::ftell(f)==long(rows.size()*sizeof(row)));
        std::fclose(f);
    }
    for(const auto& row:rows){
        check(rows,row.offset,0,0);
        check(rows,0,row.crc,row.adler);
        check(rows,0,row.crc,row.adler^1);
    }
    std::printf("%zu package links checked\n",rows.size());
#ifdef __linux__
    if(!rows.empty())for(U i=0;i<10;i++){
        double a,b;
        if(i&1){b=bench(rows,LayerLookup::find);a=bench(rows,previous);}
        else{a=bench(rows,previous);b=bench(rows,LayerLookup::find);}
        std::printf("%.2f %.2f\n",a,b);
    }
#endif
    rows.clear();
    for(U kind:{0u,2u,4u}){
        for(U id:{7u,7u,8u,7u}){
            rows.push_back({1,2,3,id,80,128,kind|(id&1),0});
            check(rows,3,5,6);
            check(rows,0,1,2);
            check(rows,4,1,2);
        }
    }
    std::puts("Layer parity passed");
}
