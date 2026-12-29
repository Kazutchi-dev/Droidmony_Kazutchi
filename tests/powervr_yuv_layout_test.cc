#include "../protocol/yuv_layout.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
int main(){
    using namespace msh_yuv;
    for(uint32_t f:{24u,25u,35u,36u})for(uint32_t w:{1080u,1260u,1920u,1u,8192u})for(uint32_t h:{2340u,2844u,1080u,1u,8192u}){
        uint32_t stride=((w*pixelBytes(f)+255)&~255u);
        uint64_t uv=(legacyOffset(stride,h)+4095)&~4095ull,size=uv+uint64_t(stride)*((h+1)/2);
        for(uint32_t mode=1;mode<=2;mode++){Layout a{stride,mode,uv,size};assert(valid(a,w,h,f));a.size=uv;assert(!valid(a,w,h,f));a.size=size;a.uv=0;assert(!valid(a,w,h,f));a.uv=uv;a.mode=0;assert(!valid(a,w,h,f));}
    }
    assert(!valid({256,1,4096,8192},0,16,24));
    assert(!valid({256,1,4096,8192},64,16,12));
    puts("PowerVR YUV layout validation passed (200 valid layouts and 602 negative checks)");
}
