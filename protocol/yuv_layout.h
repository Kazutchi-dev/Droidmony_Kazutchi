#pragma once
#include <stdint.h>
namespace msh_yuv {
constexpr bool format(uint32_t f){return f==24||f==25||f==35||f==36;}
constexpr uint32_t pixelBytes(uint32_t f){return f==35||f==36?2:1;}
constexpr uint64_t legacyOffset(uint32_t stride,uint32_t h){return uint64_t(stride)*((uint64_t(h)+1)&~1ull);}
struct Layout {uint32_t stride,mode; uint64_t uv,size;};
// mode 1: native DRM linear modifier; mode 2: native Vulkan linear tiling.
constexpr bool valid(Layout l,uint32_t w,uint32_t h,uint32_t fmt){
    return format(fmt)&&w&&h&&w<=8192&&h<=8192&&
        (l.mode==1||l.mode==2)&&l.stride>=((uint64_t(w)+1)&~1ull)*pixelBytes(fmt)&&
        !(l.stride%pixelBytes(fmt))&&l.uv>=uint64_t(l.stride)*h&&
        l.size>0&&l.size<(1ull<<31)&&l.uv<=l.size&&
        uint64_t(l.stride)*((uint64_t(h)+1)/2)<=l.size-l.uv;
}
}
