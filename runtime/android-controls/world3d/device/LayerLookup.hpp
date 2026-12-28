#pragma once
#include "Stream.hpp"
#include <vector>

namespace world3d {
struct Illumination {
    U crc,adler,offset,light,stored,decoded,flags,checksum;
};
static_assert(sizeof(Illumination)==32);

// Pointers into the immutable table survive reuse of both DDS scratch buffers.
struct LayerLookup {
    const Illumination* selected[2]{};
    bool ambiguous[2]{};
    void add(const Illumination& row){
        if(row.flags>3)return;
        const U slot=row.flags>>1;
        if(selected[slot]&&selected[slot]->light!=row.light)ambiguous[slot]=true;
        selected[slot]=&row;
    }
    const Illumination* get(U kind)const{
        return kind>2||(kind&1)||ambiguous[kind>>1]?nullptr:selected[kind>>1];
    }
    static LayerLookup find(const std::vector<Illumination>& rows,U offset,U crc,U adler){
        LayerLookup result;
        if(offset){
            for(const auto& row:rows)if(row.offset==offset)result.add(row);
        }else{
            for(const auto& row:rows)if(row.crc==crc&&row.adler==adler)result.add(row);
        }
        return result;
    }
};
}
