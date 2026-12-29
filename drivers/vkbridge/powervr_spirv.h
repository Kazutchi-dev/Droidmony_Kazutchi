#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// Adapted from lijy91's PowerVR workaround in NarYuki/Droidmony PR #51.
// A UNORM8 input-attachment value of 127/255 rounds upward in FP16,
// changing the result of DDGR's ceil-based stencil test.
namespace msh_spirv {
inline bool inspect(const uint32_t* code,size_t words,bool& inputAttachment,bool& relaxed){
    inputAttachment=relaxed=false;
    if(!code||words<5||code[0]!=0x07230203u)return false;
    for(size_t i=5;i<words;){
        const uint32_t length=code[i]>>16, op=code[i]&65535;
        if(!length||length>words-i)return false;
        inputAttachment|=op==17&&length==2&&code[i+1]==40;
        relaxed|=(op==71&&length==3&&code[i+2]==0)||(op==72&&length==4&&code[i+3]==0);
        i+=length;
    }
    return true;
}
inline size_t fullPrecision(const uint32_t* code,size_t words,uint32_t* out){
    bool attachment,relaxed;
    if(!inspect(code,words,attachment,relaxed)||!attachment||!relaxed)return 0;
    memmove(out,code,5*sizeof(*code));
    size_t written=5;
    for(size_t i=5;i<words;){
        const uint32_t length=code[i]>>16, op=code[i]&65535;
        if(!((op==71&&length==3&&code[i+2]==0)||(op==72&&length==4&&code[i+3]==0))){
            memmove(out+written,code+i,length*sizeof(*code));
            written+=length;
        }
        i+=length;
    }
    return written;
}
}
