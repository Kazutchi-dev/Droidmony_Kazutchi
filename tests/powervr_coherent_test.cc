#include "../drivers/vkbridge/coherent_shadow.h"
#include <array>
#include <cassert>
#include <cstdio>
#include <random>
int main(){
    constexpr size_t N=259;
    std::mt19937 rng(0x1010);
    for(unsigned round=0;round<1024;++round){
        std::array<uint8_t,N> guest{},gpu{},shadow{};
        for(size_t p=0;p<N;++p)guest[p]=gpu[p]=shadow[p]=uint8_t(rng());
        // Disjoint GPU and guest writes, including odd offsets/partial blocks.
        for(size_t p=0;p<N;++p){ if(p%3==0)guest[p]^=0x55; else if(p%3==1)gpu[p]^=0xaa; }
        auto old=shadow, g=guest, v=gpu;
        size_t from=round%N, n=(round*17u)%(N-from+1);
        msh_pvr::mergeCoherent(guest.data()+from,gpu.data()+from,shadow.data()+from,n,false);
        for(size_t p=0;p<N;++p){
            bool in=p>=from&&p<from+n;
            assert(guest[p]==(in&&p%3!=0?v[p]:g[p]));
            assert(shadow[p]==(in&&p%3!=0?v[p]:old[p]));
            assert(gpu[p]==v[p]);
        }
        msh_pvr::mergeCoherent(guest.data(),gpu.data(),shadow.data(),N,true);
        for(size_t p=0;p<N;++p)assert(gpu[p]==(p%3==0?g[p]:v[p]));
        msh_pvr::mergeCoherent(guest.data(),gpu.data(),shadow.data(),N,false);
        assert(guest==gpu&&shadow==gpu);
    }
    // Exercise clean pages, dirty pages, page boundaries, and tails.
    constexpr size_t M=4096*5+137;
    std::array<uint8_t,M> guest{},gpu{},shadow{};
    for(unsigned round=0;round<64;++round){
        for(size_t i=0;i<M;++i) guest[i]=gpu[i]=shadow[i]=uint8_t(rng());
        for(size_t i=0;i<M;++i){
            if(i/4096==1&&i%17==0)guest[i]^=0x55;
            if(i/4096==3||i%19==0)gpu[i]^=0xaa;
        }
        auto old=shadow,g=guest,v=gpu;
        msh_pvr::mergeCoherent(guest.data(),gpu.data(),shadow.data(),M,false);
        for(size_t i=0;i<M;++i)assert(guest[i]==(g[i]!=old[i]?g[i]:v[i]));
        msh_pvr::mergeCoherent(guest.data(),gpu.data(),shadow.data(),M,true);
        for(size_t i=0;i<M;++i)assert(gpu[i]==(g[i]!=old[i]?g[i]:v[i]));
        assert(guest==gpu&&shadow==gpu);
    }
    puts("PowerVR coherent staging: 1024 randomized range/merge and 64 multi-page cases passed");
}
