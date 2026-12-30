#pragma once
#include "vib.h"

// Compact representation: original header, followed by live frequency,
// duration and amplitude arrays, without unused slots or tail padding.
// The full legacy record remains accepted; at maximum count its layout
// is identical to the compact record.
namespace msh_vib {
using Size=__SIZE_TYPE__;
constexpr Size header=__builtin_offsetof(VibMsg,frequencies);
constexpr u32 compactVersion=1;
static_assert(header==40&&sizeof(VibMsg)==9256);
inline bool valid(const VibMsg& q){return q.count<=VIB_MAX_STEPS&&!q.overflow;}
inline Size bytes(u32 count){return header+Size(count)*9;}
template<class Iov> unsigned vectors(VibMsg& q,Iov (&v)[4]){
    v[0]={&q,header};
    if(!q.count)return 1;
    v[1]={q.frequencies,Size(q.count)*sizeof(q.frequencies[0])};
    v[2]={q.durations,Size(q.count)*sizeof(q.durations[0])};
    v[3]={q.amplitudes,Size(q.count)*sizeof(q.amplitudes[0])};
    return 4;
}
// recvmsg writes the record directly into the object. Expand backwards
// into the fixed in-memory representation without allocating another buffer.
inline bool unpack(VibMsg& q,Size received){
    if(received<header||received>sizeof(q)||!valid(q))return false;
    if(received==sizeof(q))return true;
    if(received!=bytes(q.count))return false;
    auto* payload=reinterpret_cast<u8*>(&q)+header;
    Size n=q.count;
    if(n){
        __builtin_memmove(q.amplitudes,payload+8*n,n);
        __builtin_memmove(q.durations,payload+4*n,4*n);
    }
    return true;
}
}
