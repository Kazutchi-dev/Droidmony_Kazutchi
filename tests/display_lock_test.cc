#include "../native/display_lock.h"
#include <cassert>
#include <cstdio>
#include <thread>
#include <vector>
#include <linux/futex.h>
#include <sys/syscall.h>
#include <unistd.h>

struct LinuxFutex {
    static void wait(unsigned* state,unsigned value){
        syscall(SYS_futex,state,FUTEX_WAIT_PRIVATE,value,nullptr);
    }
    static void wake(unsigned* state){
        syscall(SYS_futex,state,FUTEX_WAKE_PRIVATE,1);
    }
};

int main(){
    DisplayLock<LinuxFutex> lock;
    unsigned count=0;
    std::vector<std::thread> threads;
    lock.lock();
    for(unsigned i=0;i<8;++i)threads.emplace_back([&]{
        for(unsigned j=0;j<50000;++j){
            lock.lock();
            ++count;
            lock.unlock();
        }
    });
    lock.unlock();
    for(auto& thread:threads)thread.join();
    assert(count==400000);
    puts("Display lock: 400,000 critical sections completed across eight threads");
}
