#include "../drivers/vkbridge/coherent_shadow.h"
#include "../runtime/bytes_compare.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <random>
#include <vector>
#include <sys/mman.h>
#include <unistd.h>
int main(){
    std::mt19937 rng(0x1234);
    std::array<uint8_t,64> line{},zero{};
    for(unsigned pos=0;pos<64;++pos){
        for(unsigned v=1;v<256;++v){
            line[pos]=uint8_t(v);
            assert(msh_pvr::dirtyBytes(line.data(),zero.data(),64)==(uint64_t(1)<<pos));
        }
        line[pos]=0;
    }
    for(unsigned round=0;round<4096;++round){
        uint64_t expected=0;
        size_t n=round%65;
        for(size_t i=0;i<n;++i){
            line[i]=(rng()&1)?uint8_t(rng()):0;
            if(line[i])expected|=uint64_t(1)<<i;
        }
        assert(msh_pvr::dirtyBytes(line.data(),zero.data(),n)==expected);
    }
    constexpr size_t N=4096*3+137;
    std::vector<uint8_t> g(N),v(N),s(N);
    for(unsigned round=0;round<512;++round){
        for(size_t i=0;i<N;++i)g[i]=v[i]=s[i]=uint8_t(rng());
        for(size_t i=0;i<N;++i){
            if(rng()%(round%5==0?2:83)==0)g[i]^=0x55;
            if(rng()%31==0)v[i]^=0xaa;
        }
        auto eg=g,ev=v,es=s;
        size_t from=rng()%N,n=rng()%(N-from+1);
        bool upload=round&1;
        for(size_t i=from;i<from+n;++i){
            bool dirty=eg[i]!=es[i];
            if(upload&&dirty)ev[i]=es[i]=eg[i];
            if(!upload&&!dirty)eg[i]=es[i]=ev[i];
        }
        msh_pvr::mergeCoherent(g.data()+from,v.data()+from,s.data()+from,n,upload);
        assert(g==eg&&v==ev&&s==es);
    }
    size_t page=size_t(sysconf(_SC_PAGESIZE));
    auto* p=static_cast<uint8_t*>(mmap(nullptr,4*page,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0));
    assert(p!=MAP_FAILED);
    auto* a=p;auto* b=p+2*page;
    assert(!mprotect(a,page,PROT_READ|PROT_WRITE));
    assert(!mprotect(b,page,PROT_READ|PROT_WRITE));
    memset(a,0x80,page);memset(b,0x80,page);
    for(size_t n=0;n<=page;++n){
        auto* x=a+page-n;auto* y=b+page-n;
        assert(msh_memory::compare(x,y,n)==0);
        if(n){
            for(size_t i: {size_t(0),n/2,n-1}){
                y[i]=0xff;assert(msh_memory::compare(x,y,n)==-127);
                y[i]=0x01;assert(msh_memory::compare(x,y,n)==127);
                y[i]=0x80;
            }
        }
    }
    assert(!munmap(p,4*page));
    puts("Dirty-byte masks, 512 staging merges, and scalar comparison guard-page tests passed");
}
