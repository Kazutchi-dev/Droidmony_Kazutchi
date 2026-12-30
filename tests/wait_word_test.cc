#include "../native/wait_word.h"
#include <atomic>
#include <cassert>
#include <cstdio>
#include <thread>
#include <vector>
#include <linux/futex.h>
#include <sys/syscall.h>
#include <unistd.h>

struct LinuxFutex {
    static inline std::atomic<unsigned> waits{0};
    static void wait(int* state,int value){
        ++waits;
        syscall(SYS_futex,state,FUTEX_WAIT_PRIVATE,value,nullptr);
    }
    static void wakeAll(int* state){
        syscall(SYS_futex,state,FUTEX_WAKE_PRIVATE,0x7fffffff);
    }
};
int main(){
    int ready=0;
    msh_native::publish<LinuxFutex>(ready,1280);
    assert(msh_native::waitNonzero<LinuxFutex>(ready)==1280);
    assert(LinuxFutex::waits==0);
    for(unsigned round=0;round<64;++round){
        ready=0;
        int height=0;
        LinuxFutex::waits=0;
        std::vector<std::thread> readers;
        for(unsigned i=0;i<8;++i)readers.emplace_back([&]{
            assert(msh_native::waitNonzero<LinuxFutex>(ready)==1280);
            assert(height==2856);
        });
        if(round%2==0)while(LinuxFutex::waits<8)std::this_thread::yield();
        height=2856;
        msh_native::publish<LinuxFutex>(ready,1280);
        for(auto& reader:readers)reader.join();
    }
    puts("wait_word: 512 readers, early/late publication and release/acquire passed");
}
