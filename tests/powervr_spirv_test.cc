#include "../drivers/vkbridge/powervr_spirv.h"
#include <cassert>
#include <cstdio>

int main(){
    uint32_t shader[]{
        0x07230203,0x00010000,0,32,0,
        0x00020011,1,0x00020011,40,
        0x00030047,4,0,0x00040048,3,1,0,
        0x00040047,5,30,2,0x00010000
    };
    constexpr size_t count=sizeof(shader)/sizeof(*shader);
    uint32_t out[count]{};
    assert(msh_spirv::fullPrecision(shader,count,out)==count-7);
    assert(msh_spirv::fullPrecision(shader,count,shader)==count-7);
    assert(!memcmp(shader,out,(count-7)*sizeof(*shader)));
    assert(out[9]==0x00040047&&out[11]==30&&out[12]==2);
    for(size_t n=0;n<9;n++)assert(!msh_spirv::fullPrecision(shader,n,out));
    shader[8]=1;
    assert(!msh_spirv::fullPrecision(shader,count-7,out));
    shader[8]=40;
    shader[9]=0xffff0047;
    assert(!msh_spirv::fullPrecision(shader,count-7,out));
    puts("PowerVR SPIR-V: attachment precision, in-place rewrite, other decorations and bounds passed");
}
