#pragma once
#include <android/hardware_buffer.h>
#include <dlfcn.h>
// Exercise the existing guest image import contract, not just extension names.
// This is deliberately small and fail-closed: no kernel or vendor driver changes.
namespace msh_pvr {
static bool imageProbe(VkPhysicalDevice gpu,VkDevice d,VkQueue q,uint32_t family,bool foreign){
    auto fail=[](const char* s,VkResult r=VK_ERROR_UNKNOWN){printf("Image probe: %s (%d)\n",s,int(r));fflush(stdout);return false;};
    constexpr uint32_t width=64,height=64,row=width*4;
    AHardwareBuffer_Desc desc{};
    desc.width=width;desc.height=height;desc.layers=1;desc.format=AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM;
    // Match native/screen.cc's CPU-readable sampled/color-output display allocation.
    desc.usage=0x33ull|0x100ull|0x200ull|0x800ull;
    AHardwareBuffer* ahb=nullptr;
    if(AHardwareBuffer_allocate(&desc,&ahb)||!ahb)return fail("AHardwareBuffer_allocate");
    AHardwareBuffer_describe(ahb,&desc);
    if(desc.stride*4!=row)return fail("allocator stride differs from guest");
    struct Handle {int version,numFds,numInts,data[1];};
    using NativeHandle=const void*(*)(const AHardwareBuffer*);
    auto native=(NativeHandle)dlsym(RTLD_DEFAULT,"AHardwareBuffer_getNativeHandle");
    if(!native){void* lib=dlopen("libnativewindow.so",RTLD_NOW|RTLD_LOCAL);if(lib)native=(NativeHandle)dlsym(lib,"AHardwareBuffer_getNativeHandle");}
    if(!native){void* lib=dlopen("libandroid.so",RTLD_NOW|RTLD_LOCAL);if(lib)native=(NativeHandle)dlsym(lib,"AHardwareBuffer_getNativeHandle");}
    auto* handle=native?(const Handle*)native(ahb):nullptr;
    if(!handle||handle->numFds<1||handle->data[0]<0)return fail("AHardwareBuffer native FD");
    int fd=handle->data[0];
    auto size=lseek(fd,0,SEEK_END);
    if(size<(off_t)(row*height))return fail("DMA-BUF size");

    VkPhysicalDeviceExternalImageFormatInfo external{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_IMAGE_FORMAT_INFO};
    external.handleType=VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT;
    VkPhysicalDeviceImageDrmFormatModifierInfoEXT drm{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_DRM_FORMAT_MODIFIER_INFO_EXT};
    drm.drmFormatModifier=0;drm.sharingMode=VK_SHARING_MODE_EXCLUSIVE;drm.pNext=&external;
    VkPhysicalDeviceImageFormatInfo2 fi{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2,&drm};
    fi.format=VK_FORMAT_R8G8B8A8_UNORM;fi.type=VK_IMAGE_TYPE_2D;fi.tiling=VK_IMAGE_TILING_DRM_FORMAT_MODIFIER_EXT;
    fi.usage=VK_IMAGE_USAGE_TRANSFER_DST_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_SAMPLED_BIT;
    VkExternalImageFormatProperties ep{VK_STRUCTURE_TYPE_EXTERNAL_IMAGE_FORMAT_PROPERTIES};
    VkImageFormatProperties2 fp{VK_STRUCTURE_TYPE_IMAGE_FORMAT_PROPERTIES_2,&ep};
    auto r=vkGetPhysicalDeviceImageFormatProperties2(gpu,&fi,&fp);
    if(r||!(ep.externalMemoryProperties.externalMemoryFeatures&VK_EXTERNAL_MEMORY_FEATURE_IMPORTABLE_BIT))return fail("linear DRM RGBA8 import unsupported",r);

    VkSubresourceLayout plane{};plane.rowPitch=row;
    VkImageDrmFormatModifierExplicitCreateInfoEXT layout{VK_STRUCTURE_TYPE_IMAGE_DRM_FORMAT_MODIFIER_EXPLICIT_CREATE_INFO_EXT};
    layout.drmFormatModifier=0;layout.drmFormatModifierPlaneCount=1;layout.pPlaneLayouts=&plane;
    VkExternalMemoryImageCreateInfo em{VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO,&layout};
    em.handleTypes=VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT;
    VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,&em};
    ci.imageType=VK_IMAGE_TYPE_2D;ci.format=fi.format;ci.extent={width,height,1};ci.mipLevels=1;ci.arrayLayers=1;
    ci.samples=VK_SAMPLE_COUNT_1_BIT;ci.tiling=fi.tiling;ci.usage=fi.usage;ci.sharingMode=VK_SHARING_MODE_EXCLUSIVE;ci.initialLayout=VK_IMAGE_LAYOUT_UNDEFINED;
    VkImage img=VK_NULL_HANDLE;
    if((r=vkCreateImage(d,&ci,nullptr,&img)))return fail("vkCreateImage",r);
    auto getFd=(PFN_vkGetMemoryFdPropertiesKHR)vkGetDeviceProcAddr(d,"vkGetMemoryFdPropertiesKHR");
    VkMemoryFdPropertiesKHR fdp{VK_STRUCTURE_TYPE_MEMORY_FD_PROPERTIES_KHR};
    if(!getFd)return fail("vkGetMemoryFdPropertiesKHR missing");
    if((r=getFd(d,VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT,fd,&fdp)))return fail("DMA-BUF memory properties",r);
    VkMemoryRequirements req{};vkGetImageMemoryRequirements(d,img,&req);
    uint32_t bits=req.memoryTypeBits&fdp.memoryTypeBits;
    if(!bits||(uint64_t)size<req.size)return fail("DMA-BUF memory requirements");
    int copy=fcntl(fd,F_DUPFD_CLOEXEC,3);if(copy<0)return fail("duplicate DMA-BUF FD");
    VkMemoryDedicatedAllocateInfo dedicated{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO};dedicated.image=img;
    VkImportMemoryFdInfoKHR imp{VK_STRUCTURE_TYPE_IMPORT_MEMORY_FD_INFO_KHR,&dedicated};
    imp.handleType=VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT;imp.fd=copy;
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,&imp};
    ai.allocationSize=(uint64_t)size;ai.memoryTypeIndex=(uint32_t)__builtin_ctz(bits);
    VkDeviceMemory mem=VK_NULL_HANDLE;
    if((r=vkAllocateMemory(d,&ai,nullptr,&mem))){close(copy);return fail("DMA-BUF vkAllocateMemory",r);}
    if((r=vkBindImageMemory(d,img,mem,0)))return fail("DMA-BUF vkBindImageMemory",r);
    VkCommandPoolCreateInfo pc{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};pc.queueFamilyIndex=family;
    VkCommandPool pool=VK_NULL_HANDLE;if((r=vkCreateCommandPool(d,&pc,nullptr,&pool)))return fail("command pool",r);
    VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};ca.commandPool=pool;ca.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;ca.commandBufferCount=1;
    VkCommandBuffer cmd=VK_NULL_HANDLE;if((r=vkAllocateCommandBuffers(d,&ca,&cmd)))return fail("command buffer",r);
    VkCommandBufferBeginInfo cb{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};cb.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if((r=vkBeginCommandBuffer(cmd,&cb)))return fail("begin command",r);
    auto outside=foreign?VK_QUEUE_FAMILY_FOREIGN_EXT:VK_QUEUE_FAMILY_EXTERNAL;
    VkImageMemoryBarrier acquire{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    acquire.srcAccessMask=0;acquire.dstAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
    acquire.oldLayout=VK_IMAGE_LAYOUT_UNDEFINED;acquire.newLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    acquire.srcQueueFamilyIndex=outside;acquire.dstQueueFamilyIndex=family;acquire.image=img;
    acquire.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,nullptr,0,nullptr,1,&acquire);
    VkClearColorValue color{};color.float32[0]=1.f;color.float32[3]=1.f;
    vkCmdClearColorImage(cmd,img,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,&color,1,&acquire.subresourceRange);
    auto release=acquire;release.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;release.dstAccessMask=0;
    release.oldLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;release.newLayout=VK_IMAGE_LAYOUT_GENERAL;
    release.srcQueueFamilyIndex=family;release.dstQueueFamilyIndex=outside;
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,0,0,nullptr,0,nullptr,1,&release);
    if((r=vkEndCommandBuffer(cmd)))return fail("end command",r);
    VkFenceCreateInfo fc{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};VkFence fence=VK_NULL_HANDLE;
    if((r=vkCreateFence(d,&fc,nullptr,&fence)))return fail("fence",r);
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};si.commandBufferCount=1;si.pCommandBuffers=&cmd;
    if((r=vkQueueSubmit(q,1,&si,fence)))return fail("image clear submit",r);
    if((r=vkWaitForFences(d,1,&fence,VK_TRUE,5000000000ull)))return fail("image clear timeout/fence",r);
    void* pixels=nullptr;
    if(AHardwareBuffer_lock(ahb,AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN,-1,nullptr,&pixels)||!pixels)return fail("AHardwareBuffer_lock");
    bool valid=true;auto* bytes=(const uint8_t*)pixels;
    for(uint32_t y=0;y<height;y++)for(uint32_t x=0;x<width;x++){
        auto* px=bytes+y*row+x*4;valid&=px[0]==255&&px[1]==0&&px[2]==0&&px[3]==255;
    }
    if(AHardwareBuffer_unlock(ahb,nullptr))valid=false;
    vkDestroyFence(d,fence,nullptr);vkDestroyCommandPool(d,pool,nullptr);
    vkDestroyImage(d,img,nullptr);vkFreeMemory(d,mem,nullptr);AHardwareBuffer_release(ahb);
    if(!valid)return fail("RGBA readback mismatch");
    puts("Image probe: 4096 GPU-cleared pixels match");
    return true;
}
}
