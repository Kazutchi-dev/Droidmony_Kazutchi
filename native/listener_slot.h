#pragma once

namespace msh_native {
// Own only the published descriptor number; the accept worker owns its
// lifetime. Its descriptor cannot be reused until that worker retires.
template<class Lock,class Ops> class ListenerSlot {
    Lock lock;
    int fd=-1;
public:
    template<class Start> int install(int next,Start start){
        lock.lock();
        int error=start(next);
        if(!error){
            int old=fd;fd=next;
            if(old>=0)Ops::interrupt(old);
        }
        lock.unlock();
        if(error)Ops::closeFd(next);
        return error;
    }
    bool current(int owned){
        lock.lock();bool yes=fd==owned;lock.unlock();return yes;
    }
    void retire(int owned){
        lock.lock();
        if(fd==owned)fd=-1;
        Ops::closeFd(owned);
        lock.unlock();
    }
};
}
