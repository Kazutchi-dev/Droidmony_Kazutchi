#pragma once
#include "disp.h"

namespace msh_pcm {
using Size=__SIZE_TYPE__;
constexpr Size dataOffset=4096;
inline bool powerOfTwo(u32 cap){return cap&&!(cap&(cap-1));}
inline bool valid(u32 cap,u32 fb,Size bytes){
    return powerOfTwo(cap)&&fb&&bytes>=dataOffset&&cap<=(bytes-dataOffset)/fb;
}
// Count is bounded by capacity at both endpoints. The mask is also
// correct when the shared 32-bit frame counter wraps.
// Publish only when a callback actually changes the shared state. Keep the
// existing whole-period wake threshold, including drain and fill changes.
struct Progress {bool publish,wake;};
inline Progress playbackProgress(u32 oldRd,u32 rd,u32 oldFill,u32 fill,u32 have,u32 part,bool last){
    bool progress=oldRd!=rd||oldFill!=fill;
    return {progress,progress&&(last||fill>oldFill||(have<=fill&&part<=fill-have))};
}
struct Span {u32 at,first,second;};
inline Span spans(u32 cap,u32 counter,u32 count){
    u32 at=counter&(cap-1), first=count<cap-at?count:cap-at;
    return {at,first,count-first};
}
inline void write(u8* ring,const u8* source,u32 cap,u32 fb,u32 counter,u32 count){
    if(!count)return;
    auto x=spans(cap,counter,count);
    __builtin_memcpy(ring+Size(x.at)*fb,source,Size(x.first)*fb);
    if(x.second)__builtin_memcpy(ring,source+Size(x.first)*fb,Size(x.second)*fb);
}
inline void read(u8* target,const u8* ring,u32 cap,u32 fb,u32 counter,u32 count){
    if(!count)return;
    auto x=spans(cap,counter,count);
    __builtin_memcpy(target,ring+Size(x.at)*fb,Size(x.first)*fb);
    if(x.second)__builtin_memcpy(target+Size(x.first)*fb,ring,Size(x.second)*fb);
}
}
