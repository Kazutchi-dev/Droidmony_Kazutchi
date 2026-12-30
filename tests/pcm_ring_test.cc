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
    // A callback which emits only silence must not make a sleeping writer
    // runnable. A genuine change still publishes before the futex wake.
    unsigned signals=0;
    for(u32 oldRd:{0u,1u,0xffffffffu})
      for(u32 advance:{0u,1u,16u})
        for(u32 oldFill:{32u,64u,128u})
          for(u32 fill:{32u,64u,128u})
            for(u32 have:{0u,16u,32u,64u,128u})
              for(bool last:{false,true}){
                auto result=msh_pcm::playbackProgress(oldRd,oldRd+advance,oldFill,fill,have,16,last);
                bool changed=advance!=0||oldFill!=fill;
                assert(result.publish==changed);
                assert(result.wake==(changed&&(last||fill>oldFill||u64(have)+16<=fill)));
                ++signals;
              }
    auto idle=msh_pcm::playbackProgress(5,5,64,64,0,16,false);
    assert(!idle.publish&&!idle.wake);
    auto drain=msh_pcm::playbackProgress(0xffffffffu,0,64,64,63,16,true);
    assert(drain.publish&&drain.wake);
    printf("pcm_ring: %u bit-exact wrap, counter-overflow and frame-width cases; %u notification cases passed\n",cases,signals);
}
