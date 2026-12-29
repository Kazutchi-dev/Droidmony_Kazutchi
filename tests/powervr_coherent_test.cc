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
    puts("PowerVR coherent staging: 1024 randomized range/merge cases passed");
}
