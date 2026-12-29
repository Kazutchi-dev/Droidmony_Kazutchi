#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#if defined(__aarch64__)
#include <arm_neon.h>
#endif

// Staging mappings cannot share the driver's native pointer. Keep the last
// synchronized guest bytes so a fence readback does not erase later host
// writes and a submission does not write back untouched, potentially stale bytes.
// The caller must still respect Vulkan execution/memory synchronization.
namespace msh_pvr {
// The guest and shadow already agree for these bytes. Read the native
// mapping once and leave both cached copies alone if the GPU did not change
// the line. The native coherent PowerVR mapping can be uncached on the CPU.
inline void readClean(uint8_t* guest,const uint8_t* gpu,uint8_t* shadow,size_t n){
#if defined(__aarch64__)
    for(;n>=64;n-=64,guest+=64,gpu+=64,shadow+=64){
        auto a=vld1q_u8(gpu);
        auto b=vld1q_u8(gpu+16);
        auto c=vld1q_u8(gpu+32);
        auto d=vld1q_u8(gpu+48);
        auto ab=vorrq_u8(veorq_u8(a,vld1q_u8(shadow)),veorq_u8(b,vld1q_u8(shadow+16)));
        auto cd=vorrq_u8(veorq_u8(c,vld1q_u8(shadow+32)),veorq_u8(d,vld1q_u8(shadow+48)));
        if(!vmaxvq_u8(vorrq_u8(ab,cd)))continue;
        vst1q_u8(guest,a);vst1q_u8(shadow,a);
        vst1q_u8(guest+16,b);vst1q_u8(shadow+16,b);
        vst1q_u8(guest+32,c);vst1q_u8(shadow+32,c);
        vst1q_u8(guest+48,d);vst1q_u8(shadow+48,d);
    }
#endif
    if(n){memcpy(guest,gpu,n);memcpy(shadow,guest,n);}
}

// A line is at most 64 bytes. Each bit corresponds to one differing byte.
inline uint64_t dirtyBytes(const uint8_t* guest,const uint8_t* shadow,size_t n){
    uint64_t mask=0;
    size_t p=0;
    for(;p+8<=n;p+=8){
        uint64_t a,b; memcpy(&a,guest+p,8);memcpy(&b,shadow+p,8);
        auto x=a^b;
        // Set the high bit of every nonzero byte without carry between bytes.
        auto high=(((x&0x7f7f7f7f7f7f7f7full)+0x7f7f7f7f7f7f7f7full)|x)&0x8080808080808080ull;
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
        high=__builtin_bswap64(high);
#endif
        mask|=(((high>>7)*0x0102040810204080ull)>>56)<<p;
    }
    for(;p<n;++p)if(guest[p]!=shadow[p])mask|=uint64_t(1)<<p;
    return mask;
}
// Keep the common clean-page loop small; dirty lines take the slow path.
__attribute__((noinline)) inline void mergeDirty(uint8_t* guest,uint8_t* gpu,uint8_t* shadow,size_t k,bool upload){
    uint64_t mask=dirtyBytes(guest,shadow,k);
    if(!upload)mask=(~mask)&(k==64?~uint64_t(0):(uint64_t(1)<<k)-1);
    auto* src=upload?guest:gpu;
    auto* dst=upload?gpu:guest;
    while(mask){
        unsigned p=__builtin_ctzll(mask);
        uint64_t shifted=mask>>p;
        unsigned len=~shifted?__builtin_ctzll(~shifted):64;
        if(len==1){const uint8_t value=src[p];dst[p]=value;shadow[p]=value;}
        else{memcpy(dst+p,src+p,len);memcpy(shadow+p,upload?src+p:dst+p,len);}
        if(len==64)break;
        mask&=~(((uint64_t(1)<<len)-1)<<p);
    }
}
inline void mergeCoherent(uint8_t* guest,uint8_t* gpu,uint8_t* shadow,size_t n,bool upload){
    while(n){
        size_t page=n<4096?n:4096;
        if(!memcmp(guest,shadow,page)){
            if(!upload)readClean(guest,gpu,shadow,page);
            guest+=page;gpu+=page;shadow+=page;n-=page;
            continue;
        }
        // Batch adjacent clean readbacks within this page. Never include
        // a dirty line in the bulk copy, even for a partial final line.
        size_t left=page;
        size_t clean=0;
        while(left){
            size_t k=left<64?left:64;
            if(!memcmp(guest,shadow,k)){
                if(!upload)clean+=k;
            }else{
                if(clean){
                    readClean(guest-clean,gpu-clean,shadow-clean,clean);
                    clean=0;
                }
                mergeDirty(guest,gpu,shadow,k,upload);
            }
            guest+=k;gpu+=k;shadow+=k;left-=k;n-=k;
        }
        if(clean)readClean(guest-clean,gpu-clean,shadow-clean,clean);
    }
}
}
