#pragma once
#include "disp.h"

namespace msh_disp {
using Size=__SIZE_TYPE__;
constexpr Size ancillaryHeader=16;
// Native Linux ARM64 cmsghdr: size_t length, int level, int type.
// Linux returns only descriptors that fit in the supplied control buffer;
// the caller must close them even when the data record was truncated.
template<class Close> int takeFds(const void* control,Size bytes,int* out,unsigned cap,Close closeFd){
    const auto* p=static_cast<const u8*>(control);
    unsigned count=0;
    bool bad=false;
    for(Size at=0;bytes-at>=ancillaryHeader;){
        u64 len; int level,type;
        __builtin_memcpy(&len,p+at,8);
        __builtin_memcpy(&level,p+at+8,4);
        __builtin_memcpy(&type,p+at+12,4);
        if(len<ancillaryHeader||len>bytes-at){bad=true;break;}
        if(level==1&&type==1){
            if((len-ancillaryHeader)%sizeof(int))bad=true;
            for(Size off=ancillaryHeader;off+sizeof(int)<=len;off+=sizeof(int)){
                int fd;__builtin_memcpy(&fd,p+at+off,sizeof fd);
                if(count<cap)out[count++]=fd;
                else{closeFd(fd);bad=true;}
            }
        }
        Size step=(Size(len)+7)&~Size(7);
        if(step>bytes-at)break;
        at+=step;
    }
    if(bad){while(count)closeFd(out[--count]);return -1;}
    return (int)count;
}
inline bool validRecord(const DMsg& m,Size bytes){
    if(bytes<D_HEAD||bytes>sizeof(DMsg))return false;
    if(m.type==D_SHOW)return m.n<=D_MAXL&&bytes==D_HEAD+Size(m.n)*sizeof(DLayer);
    return true;
}
// Always consume received rights before interpreting the payload length.
// A zero-byte SOCK_SEQPACKET record may carry real SCM_RIGHTS descriptors.
template<class Close> int finishRecord(const DMsg& m,Size bytes,bool truncated,const void* control,Size controlBytes,int* out,unsigned cap,Close closeFd){
    int n=takeFds(control,controlBytes,out,cap,closeFd);
    if(n<0)return -1;
    if(truncated||!validRecord(m,bytes)){
        while(n)closeFd(out[--n]);
        return -1;
    }
    return n;
}
}
