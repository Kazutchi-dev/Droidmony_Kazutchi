#include "../drivers/vkbridge/powervr_policy.h"
#include <cassert>
int main(){
    static_assert(msh_pvr::isVendor(0x1010));
    static_assert(!msh_pvr::isVendor(0x13b5));
    static_assert(!msh_pvr::isVendor(0x5143));
    for(unsigned f=0;f<64;f++)assert(msh_pvr::coherentHost(f)==(bool(f&2)&&bool(f&4)));
}
