#pragma once
#include "bytes.h"
namespace msh_memory {
// Scalar, exact lexicographic comparison: no SIMD state changes and no
// reads past the supplied size, including unaligned input and page ends.
inline int compare(const void* a,const void* b,Size n){
    auto* x=static_cast<const Byte*>(a);
    auto* y=static_cast<const Byte*>(b);
    while(n>=8){
        Word u=reinterpret_cast<const Block*>(x)->value;
        Word v=reinterpret_cast<const Block*>(y)->value;
        Word diff=u^v;
        if(diff){
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
            unsigned shift=56u-(unsigned(__builtin_clzll(diff))&~7u);
#else
            unsigned shift=unsigned(__builtin_ctzll(diff))&~7u;
#endif
            return int((u>>shift)&255)-int((v>>shift)&255);
        }
        x+=8;y+=8;n-=8;
    }
    while(n--){
        if(*x!=*y)return int(*x)-int(*y);
        ++x;++y;
    }
    return 0;
}
}
