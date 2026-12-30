#include "../native/display_lock.h"
#include "../native/vib_queue.h"
#include <atomic>
#include <cassert>
#include <cstdio>
#include <thread>
#include <vector>
#include <linux/futex.h>
#include <sys/syscall.h>
#include <unistd.h>

struct LinuxFutex {
    static inline std::atomic<unsigned> waits{0},wakes{0};
    static void wait(unsigned* state,unsigned value){
        ++waits;
        syscall(SYS_futex,state,FUTEX_WAIT_PRIVATE,value,nullptr);
    }
    static void wake(unsigned* state){
        ++wakes;
        syscall(SYS_futex,state,FUTEX_WAKE_PRIVATE,1);
    }
};
using Lock=DisplayLock<LinuxFutex>;
int main(){
    msh_native::VibQueue<Lock,LinuxFutex,4> queue;
    VibMsg q{},out{};
    q.op=VIB_STOP;q.session=7;q.sent_ns=1234;
    out.frequencies[0]=71;out.durations[0]=91;out.amplitudes[0]=51;
    assert(queue.push(q));queue.pop(out);
    assert(out.op==q.op&&out.session==7&&out.sent_ns==1234&&out.count==0);
    assert(out.frequencies[0]==71&&out.durations[0]==91&&out.amplitudes[0]==51);
    assert(LinuxFutex::wakes==0&&LinuxFutex::waits==0);
    q.count=VIB_MAX_STEPS+1;assert(!queue.push(q));
    q.count=0;q.overflow=1;assert(!queue.push(q));q.overflow=0;
    q.op=VIB_WAVE;q.count=VIB_MAX_STEPS;
    for(unsigned i=0;i<q.count;++i){q.frequencies[i]=100+i;q.durations[i]=1+i;q.amplitudes[i]=i%256;}
    assert(queue.push(q));queue.pop(out);
    for(unsigned i=0;i<q.count;++i){assert(out.frequencies[i]==q.frequencies[i]);assert(out.durations[i]==q.durations[i]);assert(out.amplitudes[i]==q.amplitudes[i]);}
    constexpr unsigned producers=4,per=12000;
    std::vector<std::thread> threads;
    for(unsigned p=0;p<producers;++p)threads.emplace_back([&,p]{
        VibMsg packet{};packet.session=p+1;
        for(unsigned i=0;i<per;++i){
            packet.sent_ns=i;packet.op=i%3?VIB_WAVE:VIB_STOP;packet.count=i%3?3:0;
            for(unsigned j=0;j<packet.count;++j){packet.frequencies[j]=150+j;packet.durations[j]=i+j+1;packet.amplitudes[j]=p+j+1;}
            assert(queue.push(packet));
        }
    });
    unsigned seen[producers]={};
    for(unsigned i=0;i<producers*per;++i){
        queue.pop(out);assert(out.session>=1&&out.session<=producers);
        unsigned p=out.session-1,n=seen[p]++;
        assert(out.sent_ns==n&&out.op==(n%3?VIB_WAVE:VIB_STOP)&&out.count==(n%3?3u:0u));
        for(unsigned j=0;j<out.count;++j){assert(out.frequencies[j]==int(150+j));assert(out.durations[j]==n+j+1);assert(out.amplitudes[j]==p+j+1);}
    }
    for(auto& thread:threads)thread.join();
    for(auto n:seen)assert(n==per);
    assert(LinuxFutex::waits>0&&LinuxFutex::wakes>0);
    printf("vib_queue: %u ordered packets, 1024 segments, invalid and idle paths passed; fixed packet %zu bytes, header %zu bytes\n",producers*per,sizeof(VibMsg),__builtin_offsetof(VibMsg,frequencies));
}
