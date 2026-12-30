#include "../protocol/pcm_ring.h"
#include <cassert>
#include <cstdio>
#include <vector>
int main(){
    unsigned cases=0;
    for(u32 cap:{1u,2u,4u,8u,32u,1024u,16384u})
      for(u32 fb:{2u,3u,4u,6u,8u,24u,32u}){
        assert(msh_pcm::valid(cap,fb,4096+cap*fb));
        assert(!msh_pcm::valid(cap,fb,4096+cap*fb-1));
        for(u32 pos:{0u,1u,cap-1,cap+1,0xfffffffeu,0xffffffffu})
          for(u32 n:{0u,1u,cap/2,cap-1,cap}){
            std::vector<u8> ring(cap*fb,0x5a),expected=ring,in(n*fb),out(n*fb,0);
            for(size_t i=0;i<in.size();++i)in[i]=(i*37+pos)%251;
            for(u32 i=0;i<n;++i)for(u32 b=0;b<fb;++b)
                expected[((pos+i)%cap)*fb+b]=in[i*fb+b];
            msh_pcm::write(ring.data(),in.data(),cap,fb,pos,n);
            assert(ring==expected);
            msh_pcm::read(out.data(),ring.data(),cap,fb,pos,n);
            assert(out==in);++cases;
          }
      }
    assert(!msh_pcm::valid(0,4,8192)&&!msh_pcm::valid(3,4,8192));
    assert(!msh_pcm::valid(1024,0,8192)&&!msh_pcm::valid(1024,4,4095));
    printf("pcm_ring: %u bit-exact wrap, counter-overflow and frame-width cases passed\n",cases);
}
