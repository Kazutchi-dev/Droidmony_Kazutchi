#pragma once
#include <stdint.h>
namespace msh_pvr {
constexpr bool isVendor(uint32_t vendor) { return vendor==0x1010u; }
// Vulkan HOST_VISIBLE=2 and HOST_COHERENT=4; retain native type indices.
constexpr bool coherentHost(uint32_t flags) { return (flags&6u)==6u; }
}
