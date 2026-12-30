#include "../protocol/vib_wire.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <sys/socket.h>
#include <unistd.h>

static void equal(const VibMsg& a,const VibMsg& b){
    assert(a.op==b.op&&a.duration==b.duration&&a.amplitude==b.amplitude&&a.effect==b.effect);
    assert(a.count==b.count&&a.session==b.session&&a.sent_ns==b.sent_ns&&a.overflow==b.overflow);
    for(unsigned i=0;i<a.count;++i){
        assert(a.frequencies[i]==b.frequencies[i]&&a.durations[i]==b.durations[i]&&a.amplitudes[i]==b.amplitudes[i]);
    }
}
int main(){
    int fd[2];assert(socketpair(AF_UNIX,SOCK_SEQPACKET,0,fd)==0);
    for(unsigned n=0;n<=VIB_MAX_STEPS;++n){
        VibMsg q{},out{};
        q.count=n;q.op=n?VIB_WAVE:VIB_EFFECT;q.duration=20;q.amplitude=-1;q.effect=VIB_FX_TICK;q.session=7;q.sent_ns=0x123456789ull;
        for(unsigned i=0;i<n;++i){q.frequencies[i]=100+i;q.durations[i]=10+i;q.amplitudes[i]=i%256;}
        iovec vec[4];msghdr m{};m.msg_iov=vec;m.msg_iovlen=msh_vib::vectors(q,vec);
        assert(sendmsg(fd[0],&m,0)==(ssize_t)msh_vib::bytes(n));
        iovec rvec{&out,sizeof out};msghdr r{};r.msg_iov=&rvec;r.msg_iovlen=1;
        auto got=recvmsg(fd[1],&r,0);
        assert(got==(ssize_t)msh_vib::bytes(n)&&!(r.msg_flags&MSG_TRUNC));
        assert(msh_vib::unpack(out,got));equal(q,out);
        assert(send(fd[0],&q,sizeof q,0)==(ssize_t)sizeof q);
        assert(recv(fd[1],&out,sizeof out,0)==(ssize_t)sizeof out);
        assert(msh_vib::unpack(out,sizeof out));equal(q,out);
    }
    VibMsg bad{};bad.count=VIB_MAX_STEPS+1;assert(!msh_vib::unpack(bad,sizeof bad));
    bad.count=0;bad.overflow=1;assert(!msh_vib::unpack(bad,msh_vib::header));
    bad.overflow=0;bad.count=1;assert(!msh_vib::unpack(bad,msh_vib::header));
    assert(!msh_vib::unpack(bad,msh_vib::header-1));
    assert(!msh_vib::unpack(bad,sizeof bad+1));
    close(fd[0]);close(fd[1]);
    printf("vib_wire: 1025 compact and 1025 legacy socket packets passed; simple event %zu -> %zu bytes\n",sizeof(VibMsg),msh_vib::bytes(0));
}
