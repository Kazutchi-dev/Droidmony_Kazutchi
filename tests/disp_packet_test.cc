#include "../protocol/disp_packet.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <cerrno>
#include <sys/socket.h>
#include <fcntl.h>
#include <unistd.h>
#include <initializer_list>
#include <dirent.h>

int main(){
    static_assert(sizeof(cmsghdr)==msh_disp::ancillaryHeader);
    int sockets[2];assert(socketpair(AF_UNIX,SOCK_SEQPACKET,0,sockets)==0);
    int original=open("/dev/null",O_RDONLY|O_CLOEXEC);assert(original>=0);
    unsigned closed=0;
    auto closeFd=[&](int fd){assert(close(fd)==0);++closed;};
    for(unsigned count=0;count<=13;++count){
      for(unsigned cap:{0u,1u,13u}){
        DMsg m{};m.type=D_SHOW;m.n=1;
        iovec v{&m,D_HEAD+sizeof(DLayer)};msghdr h{};h.msg_iov=&v;h.msg_iovlen=1;
        alignas(8) char c[CMSG_SPACE(13*sizeof(int))]={};
        if(count){
            h.msg_control=c;h.msg_controllen=CMSG_SPACE(count*sizeof(int));
            auto* hdr=CMSG_FIRSTHDR(&h);hdr->cmsg_level=SOL_SOCKET;hdr->cmsg_type=SCM_RIGHTS;hdr->cmsg_len=CMSG_LEN(count*sizeof(int));
            for(unsigned i=0;i<count;++i)memcpy(CMSG_DATA(hdr)+i*sizeof(int),&original,sizeof(int));
        }
        assert(sendmsg(sockets[0],&h,0)==(ssize_t)v.iov_len);
        DMsg out{};iovec rv{&out,sizeof out};msghdr rh{};rh.msg_iov=&rv;rh.msg_iovlen=1;rh.msg_control=c;rh.msg_controllen=sizeof c;
        auto got=recvmsg(sockets[1],&rh,MSG_CMSG_CLOEXEC);
        assert(got==(ssize_t)v.iov_len&&!(rh.msg_flags&MSG_CTRUNC));
        assert(msh_disp::validRecord(out,got));
        unsigned before=closed;int fds[13];int n=msh_disp::takeFds(c,rh.msg_controllen,fds,cap,closeFd);
        if(count>cap){assert(n==-1&&closed-before==count);}
        else{assert(n==(int)count);for(int i=0;i<n;++i){assert(fcntl(fds[i],F_GETFD)&FD_CLOEXEC);closeFd(fds[i]);}assert(closed-before==count);}
      }
    }
    DMsg m{};m.type=D_SHOW;m.n=2;
    assert(!msh_disp::validRecord(m,D_HEAD+sizeof(DLayer)));
    assert(msh_disp::validRecord(m,D_HEAD+2*sizeof(DLayer)));
    m.n=D_MAXL+1;assert(!msh_disp::validRecord(m,sizeof m));
    m.type=D_VSYNC;assert(!msh_disp::validRecord(m,D_HEAD-1));assert(msh_disp::validRecord(m,D_HEAD));
    // Real zero-length, short, oversized and ancillary-truncated messages.
    // Check descriptor-table size too: kernel-discarded excess descriptors
    // must not be accidentally retained by either rejection path.
    auto fdCount=[](){
        DIR* d=opendir("/proc/self/fd");assert(d);unsigned n=0;
        while(readdir(d))++n;
        closedir(d);return n;
    };
    for(unsigned mode=0;mode<4;++mode){
        unsigned before=fdCount();
        char payload[sizeof(DMsg)+32]={};
        DMsg header{};header.type=D_VSYNC;memcpy(payload,&header,D_HEAD);
        size_t bytes=mode==0?0:mode==1?D_HEAD-1:mode==2?sizeof(payload):D_HEAD;
        iovec sv{payload,bytes};msghdr sh{};sh.msg_iov=&sv;sh.msg_iovlen=1;
        alignas(8) char ancillary[CMSG_SPACE(8*sizeof(int))]={};
        unsigned rights=mode==3?8:1;
        sh.msg_control=ancillary;sh.msg_controllen=CMSG_SPACE(rights*sizeof(int));
        auto* ch=CMSG_FIRSTHDR(&sh);ch->cmsg_level=SOL_SOCKET;ch->cmsg_type=SCM_RIGHTS;ch->cmsg_len=CMSG_LEN(rights*sizeof(int));
        for(unsigned i=0;i<rights;++i)memcpy(CMSG_DATA(ch)+i*sizeof(int),&original,sizeof(int));
        assert(sendmsg(sockets[0],&sh,0)==(ssize_t)bytes);
        DMsg out{};iovec rv{&out,sizeof out};msghdr rh{};rh.msg_iov=&rv;rh.msg_iovlen=1;
        rh.msg_control=ancillary;rh.msg_controllen=mode==3?CMSG_SPACE(sizeof(int)):sizeof ancillary;
        auto n=recvmsg(sockets[1],&rh,MSG_CMSG_CLOEXEC);
        assert(n>=0);int fds[13];
        assert(msh_disp::finishRecord(out,n,(rh.msg_flags&(MSG_TRUNC|MSG_CTRUNC))!=0,ancillary,rh.msg_controllen,fds,13,closeFd)==-1);
        assert(fdCount()==before);
    }
    assert(fcntl(original,F_GETFD)>=0);close(original);close(sockets[0]);close(sockets[1]);
    printf("disp_packet: 46 real socket records including empty and truncated packets, %u received fds closed, no descriptor leaks\n",closed);
}
