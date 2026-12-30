#include "../native/listener_slot.h"
#include <atomic>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <cstddef>
#include <cerrno>
#include <mutex>
#include <thread>
#include <vector>
#include <sys/socket.h>
#include <sys/un.h>
#include <fcntl.h>
#include <unistd.h>

struct Ops {
    static inline std::atomic<unsigned> interrupted{0},closed{0};
    static void interrupt(int fd){ assert(shutdown(fd,SHUT_RDWR)==0);++interrupted; }
    static void closeFd(int fd){ assert(close(fd)==0);++closed; }
};
static int listener(unsigned n){
    int fd=socket(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0);assert(fd>=0);
    sockaddr_un a{};a.sun_family=AF_UNIX;
    int len=snprintf(a.sun_path+1,sizeof(a.sun_path)-1,"msh-listener-%d-%u",getpid(),n);
    assert(bind(fd,reinterpret_cast<sockaddr*>(&a),offsetof(sockaddr_un,sun_path)+1+len)==0);
    assert(listen(fd,4)==0);return fd;
}
int main(){
    msh_native::ListenerSlot<std::mutex,Ops> slot;
    std::vector<std::thread> workers;
    std::atomic<unsigned> ready{0},done{0};
    auto start=[&](int fd){
        workers.emplace_back([&,fd]{
            assert(slot.current(fd));++ready;
            int connection=accept(fd,nullptr,nullptr);
            assert(connection<0);
            assert(!slot.current(fd));slot.retire(fd);++done;
        });
        return 0;
    };
    constexpr unsigned rounds=64;
    for(unsigned i=0;i<rounds;++i){
        int fd=listener(i);assert(slot.install(fd,start)==0);
        while(ready<=i)std::this_thread::yield();
        int rejected=listener(i+rounds);
        assert(slot.install(rejected,[](int){return EAGAIN;})==EAGAIN);
        assert(fcntl(rejected,F_GETFD)==-1&&errno==EBADF);
        assert(slot.current(fd));
        if(i)while(done<i)std::this_thread::yield();
    }
    // A final descriptor without a worker is explicitly retired by its owner.
    int last=listener(rounds*2);
    assert(slot.install(last,[](int){return 0;})==0);
    for(auto& worker:workers)worker.join();
    assert(slot.current(last));slot.retire(last);
    assert(ready==rounds&&done==rounds&&Ops::interrupted==rounds&&Ops::closed==rounds*2+1);
    puts("listener_slot: 64 real blocked accepts interrupted, 64 failed replacements preserved current listener, all 129 fds closed");
}
