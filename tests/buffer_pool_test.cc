#include "../runtime/buffer_pool.h"
#include <cassert>
#include <cstdio>
#include <random>
#include <vector>
#include <set>
#include <algorithm>
struct Buf{Buf*n{},*p{};unsigned long off{},size{},dsz{},osz{};bool freed{},async{};void*t{},*node{};Buf*next_free{},*prev_free{},*next_live{};};
struct Proc{unsigned long size{},freeasync{};Buf*bufs{};unsigned freeMask{};Buf*freebins[msh_buffers::bins]{},*live[msh_buffers::buckets]{};};
struct Block{unsigned long off,size;bool free,async;};
static void run(unsigned seed,unsigned long cap,unsigned steps){
    Proc p{};p.size=cap;p.freeasync=cap/2;p.bufs=new Buf{};p.bufs->size=cap;p.bufs->freed=true;
    msh_buffers::reset(&p);msh_buffers::insertFree(&p,p.bufs);
    std::vector<Block> ref{{0,cap,true,false}};unsigned long quota=cap/2;
    std::mt19937 rng(seed);std::vector<unsigned long> live;
    auto check=[&]{
        assert(p.freeasync==quota);size_t j=0;Buf*prev=nullptr;std::set<Buf*> fs,ls;
        for(auto*b=p.bufs;b;b=b->n){assert(j<ref.size());auto r=ref[j++];assert(b->off==r.off&&b->size==r.size&&b->freed==r.free&&b->p==prev);if(!b->freed){assert(b->async==r.async);assert(msh_buffers::lookup(&p,b->off)==b);ls.insert(b);}else{assert(!msh_buffers::lookup(&p,b->off));fs.insert(b);}prev=b;}
        assert(j==ref.size());unsigned mask=0;
        for(unsigned c=0;c<msh_buffers::bins;c++){Buf*pr=nullptr;if(p.freebins[c])mask|=1u<<c;for(auto*b=p.freebins[c];b;b=b->next_free){assert(b->freed&&b->prev_free==pr&&msh_buffers::sizeClass(b->size)==c);assert(fs.erase(b)==1);pr=b;}}
        for(unsigned h=0;h<msh_buffers::buckets;h++)for(auto*b=p.live[h];b;b=b->next_live){assert(b==p.live[h]? !b->prev_free : (b->prev_free && b->prev_free->next_live==b));assert(!b->freed&&msh_buffers::liveBucket(b->off)==h);assert(ls.erase(b)==1);}
        assert(fs.empty()&&ls.empty()&&mask==p.freeMask);
    };
    auto freeOne=[&](unsigned idx){auto off=live[idx];live[idx]=live.back();live.pop_back();auto*b=msh_buffers::lookup(&p,off);assert(b);msh_buffers::release(&p,b,[](Buf*x){delete x;});auto i=std::find_if(ref.begin(),ref.end(),[&](Block b){return b.off==off;});assert(i!=ref.end()&&!i->free);if(i->async)quota+=i->size+64;i->free=true;if(i+1!=ref.end()&&(i+1)->free){i->size+=(i+1)->size;ref.erase(i+1);}if(i!=ref.begin()&&(i-1)->free){(i-1)->size+=i->size;ref.erase(i);}assert(!msh_buffers::lookup(&p,off));};
    for(unsigned k=0;k<steps;k++){
        if(!live.empty()&&(live.size()>1000||rng()%100<47)){freeOne(rng()%live.size());}
        else{unsigned long n=(rng()%11==0)?(rng()%cap):(rng()%4096);if(k%257==0)n=0;bool as=rng()%3==0;unsigned long a=(n+15)&~15ul;if(!a)a=16;size_t best=ref.size();if(!as||quota>=a+64)for(size_t i=0;i<ref.size();i++)if(ref[i].free&&ref[i].size>=a&&(best==ref.size()||ref[i].size<ref[best].size))best=i;
            auto*b=msh_buffers::allocate(&p,n,as,[]{return new Buf{};});assert(bool(b)==(best<ref.size()));if(b){auto r=ref[best];assert(b->off==r.off&&b->size==a);ref[best]={r.off,a,false,as};if(r.size>a)ref.insert(ref.begin()+best+1,{r.off+a,r.size-a,true,false});if(as)quota-=a+64;live.push_back(r.off);}}
        if(k%97==0)check();
    }
    while(!live.empty()){freeOne(rng()%live.size());}
    check();assert(ref.size()==1&&p.bufs->size==cap&&p.freeasync==cap/2);delete p.bufs;
}
int main(){for(unsigned i=0;i<8;i++){run(i,4ul<<20,50000);run(i+100,65536,20000);}puts("buffer pool: 560000 randomized operations, reference best fit, async quota, live hash, free bins, coalescing OK");}
