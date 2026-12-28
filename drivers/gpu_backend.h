// Pure policy, shared by the display and Vulkan drivers. Turnip is always packaged.
#pragma once

namespace msh_gpu {
enum class Backend { Unsupported, Turnip, Lavapipe, Android };

constexpr Backend select(bool kgsl, bool software_installed, bool android_enabled=false) noexcept {
    if (kgsl) return Backend::Turnip;
    if (android_enabled) return Backend::Android;
    if (software_installed) return Backend::Lavapipe;
    return Backend::Unsupported;
}

constexpr bool strictPresentation(Backend backend) noexcept {
    return backend==Backend::Android || backend==Backend::Lavapipe;
}

constexpr const char* library(Backend backend) noexcept {
    switch (backend) {
    case Backend::Turnip: return "/vendor/lib64/passthrough/vulkan.tu.so";
    case Backend::Lavapipe: return "/vendor/lib64/passthrough/vulkan.lvp.so";
    case Backend::Android: return "/vendor/lib64/passthrough/vulkan.g4.so";
    case Backend::Unsupported: break;
    }
    return nullptr;
}
} // namespace msh_gpu
