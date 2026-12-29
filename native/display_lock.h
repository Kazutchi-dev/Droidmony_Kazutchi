#pragma once

// Linux private futex. The uncontended path stays in userspace.
template<class Futex> struct DisplayLock {
    alignas(4) unsigned state=0;
    void lock(){
        unsigned expected=0;
        if(__atomic_compare_exchange_n(&state,&expected,1,false,__ATOMIC_ACQUIRE,__ATOMIC_RELAXED))
            return;
        while(__atomic_exchange_n(&state,2,__ATOMIC_ACQUIRE)!=0)
            Futex::wait(&state,2);
    }
    void unlock(){
        if(__atomic_exchange_n(&state,0,__ATOMIC_RELEASE)==2)
            Futex::wake(&state);
    }
};
