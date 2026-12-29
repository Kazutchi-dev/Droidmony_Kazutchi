#pragma once
// Indexes are accessed only while the arena lock is held. The address list
// remains authoritative for coalescing; size bins preserve exact best fit.
namespace msh_buffers {
constexpr unsigned bins=20, buckets=64;
inline unsigned sizeClass(unsigned long n){
    if(n<=16)return 0;
    unsigned bit=63u-__builtin_clzll(n);
    return bit-4<bins?bit-4:bins-1;
}
inline unsigned liveBucket(unsigned long off){ return ((off>>4)*0x9e3779b97f4a7c15ull)>>58; }
template<class P> void reset(P*p){
    p->freeMask=0;
    for(auto&b:p->freebins)b=nullptr;
    for(auto&b:p->live)b=nullptr;
}
template<class P,class B> void insertFree(P*p,B*b){
    unsigned c=sizeClass(b->size);
    b->prev_free=nullptr;b->next_free=p->freebins[c];
    if(b->next_free)b->next_free->prev_free=b;
    p->freebins[c]=b;p->freeMask|=1u<<c;
}
template<class P,class B> void removeFree(P*p,B*b){
    unsigned c=sizeClass(b->size);
    if(b->prev_free)b->prev_free->next_free=b->next_free;else p->freebins[c]=b->next_free;
    if(b->next_free)b->next_free->prev_free=b->prev_free;
    if(!p->freebins[c])p->freeMask&=~(1u<<c);
    b->next_free=b->prev_free=nullptr;
}
template<class P> auto lookup(P*p,unsigned long off)->decltype(p->bufs){
    for(auto*b=p->live[liveBucket(off)];b;b=b->next_live)if(b->off==off)return b;
    return nullptr;
}
template<class P,class Make> auto allocate(P*p,unsigned long n,bool async,Make make)->decltype(p->bufs){
    if(n>p->size)return nullptr;
    n=(n+15)&~15ul;if(!n)n=16;
    if(async&&p->freeasync<n+64)return nullptr;
    decltype(p->bufs) best=nullptr;
    unsigned mask=p->freeMask&(~0u<<sizeClass(n));
    while(mask&&!best){
        unsigned c=__builtin_ctz(mask);mask&=mask-1;
        for(auto*b=p->freebins[c];b;b=b->next_free)
            if(b->size>=n&&(!best||b->size<best->size||(b->size==best->size&&b->off<best->off)))best=b;
    }
    if(!best)return nullptr;
    removeFree(p,best);
    if(best->size>n){
        auto*r=make();r->off=best->off+n;r->size=best->size-n;r->freed=true;
        r->p=best;r->n=best->n;if(r->n)r->n->p=r;best->n=r;best->size=n;
        insertFree(p,r);
    }
    best->freed=false;best->async=async;best->t=nullptr;best->node=nullptr;best->dsz=best->osz=0;
    if(async)p->freeasync-=n+64;
    unsigned h=liveBucket(best->off);best->next_live=p->live[h];// A live buffer cannot be in a free bin. Reuse its backward link.
    if(best->next_live)best->next_live->prev_free=best;
    p->live[h]=best;
    return best;
}
template<class P,class B,class Drop> void release(P*p,B*b,Drop drop){
    if(b->prev_free)b->prev_free->next_live=b->next_live;
    else p->live[liveBucket(b->off)]=b->next_live;
    if(b->next_live)b->next_live->prev_free=b->prev_free;
    b->prev_free=nullptr;
    b->next_live=nullptr;
    if(b->async)p->freeasync+=b->size+64;
    b->freed=true;
    if(b->n&&b->n->freed){
        auto*x=b->n;removeFree(p,x);b->size+=x->size;b->n=x->n;if(b->n)b->n->p=b;drop(x);
    }
    if(b->p&&b->p->freed){
        auto*x=b->p;removeFree(p,x);x->size+=b->size;x->n=b->n;if(x->n)x->n->p=x;drop(b);b=x;
    }
    insertFree(p,b);
}
}
