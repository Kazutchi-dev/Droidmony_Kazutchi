#pragma once
#include "../protocol/vib.h"

namespace msh_native {
// Only initialized, meaningful fields are copied. Keep the guest wire ABI.
inline void copyVib(VibMsg& dst,const VibMsg& src){
    __builtin_memcpy(&dst,&src,__builtin_offsetof(VibMsg,frequencies));
    if(src.count){
        __builtin_memcpy(dst.frequencies,src.frequencies,src.count*sizeof(src.frequencies[0]));
        __builtin_memcpy(dst.durations,src.durations,src.count*sizeof(src.durations[0]));
        __builtin_memcpy(dst.amplitudes,src.amplitudes,src.count*sizeof(src.amplitudes[0]));
    }
}

// Bounded FIFO with separate reader/writer wait words. No notification syscall
// on the uncontended path; wake one actual waiter after releasing the lock.
template<class Lock,class Futex,unsigned Capacity> class VibQueue {
    static_assert(Capacity>0);
    Lock lock;
    VibMsg packets[Capacity];
    unsigned head=0,count=0;
    struct Gate { alignas(4) unsigned seq=0; unsigned waiters=0; } readable,writable;
    void wait(Gate& gate){
        ++gate.waiters;
        unsigned seq=__atomic_load_n(&gate.seq,__ATOMIC_RELAXED);
        lock.unlock();
        Futex::wait(&gate.seq,seq);
        lock.lock();
        --gate.waiters;
    }
    bool changed(Gate& gate){
        if(!gate.waiters)return false;
        __atomic_add_fetch(&gate.seq,1,__ATOMIC_RELEASE);
        return true;
    }
public:
    bool push(const VibMsg& q){
        if(q.count>VIB_MAX_STEPS||q.overflow)return false;
        lock.lock();
        while(count==Capacity)wait(writable);
        copyVib(packets[(head+count++)%Capacity],q);
        bool wake=changed(readable);
        lock.unlock();
        if(wake)Futex::wake(&readable.seq);
        return true;
    }
    void pop(VibMsg& q){
        lock.lock();
        while(!count)wait(readable);
        copyVib(q,packets[head]);
        head=(head+1)%Capacity;
        --count;
        bool wake=changed(writable);
        lock.unlock();
        if(wake)Futex::wake(&writable.seq);
    }
};
}
