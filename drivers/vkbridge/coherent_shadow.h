#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// Staging mappings cannot share the driver's native pointer. Keep the last
// synchronized guest bytes so a fence readback does not erase later host
// writes and a submission does not write back untouched, potentially stale bytes.
// The caller must still respect Vulkan execution/memory synchronization.
namespace msh_pvr {
inline void mergeCoherent(uint8_t* guest,uint8_t* gpu,uint8_t* shadow,size_t n,bool upload){
    // Most persistent mappings are unchanged at a queue boundary. Compare
    // whole pages in the optimized libc routine rather than issuing 64-byte
    // calls for every cache line. Readback uses bulk copies for clean pages.
    while(n){
        size_t page=n<4096?n:4096;
        if(!memcmp(guest,shadow,page)){
            if(!upload){memcpy(guest,gpu,page);memcpy(shadow,guest,page);}
            guest+=page;gpu+=page;shadow+=page;n-=page;
            continue;
        }
        size_t left=page;
        while(left){
        size_t k=left<64?left:64;
        if(!memcmp(guest,shadow,k)){
            if(!upload){memcpy(guest,gpu,k);memcpy(shadow,guest,k);}
        }else{
            size_t p=0;
            while(p<k){
                bool dirty=guest[p]!=shadow[p];
                size_t end=p+1;
                while(end<k&&(guest[end]!=shadow[end])==dirty)++end;
                if(upload&&dirty){
                    memcpy(gpu+p,guest+p,end-p);
                    memcpy(shadow+p,guest+p,end-p);
                }else if(!upload&&!dirty){
                    memcpy(guest+p,gpu+p,end-p);
                    memcpy(shadow+p,guest+p,end-p);
                }
                p=end;
            }
        }
        guest+=k;gpu+=k;shadow+=k;left-=k;n-=k;
        }
    }
}
}
