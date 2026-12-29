#pragma once
#include "yuv_layout.h"
#include <vulkan/vulkan.h>
#include <android/log.h>
#include <pthread.h>
#include <string.h>

// Use the driver itself to choose a legal two-plane linear layout.
// No command buffers or submissions are needed. No guest-provided pointers.
namespace msh_yuv_native {
static bool query(uint32_t w,uint32_t h,uint32_t f,msh_yuv::Layout& out){
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};app.apiVersion=VK_API_VERSION_1_1;
    VkInstanceCreateInfo ic{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};ic.pApplicationInfo=&app;
    VkInstance inst=VK_NULL_HANDLE;if(vkCreateInstance(&ic,nullptr,&inst))return false;
    VkPhysicalDevice phys=VK_NULL_HANDLE, all[16];uint32_t n=16;
    VkResult r=vkEnumeratePhysicalDevices(inst,&n,all);
    if(r==VK_SUCCESS||r==VK_INCOMPLETE)for(uint32_t i=0;i<n;i++){VkPhysicalDeviceProperties p{};vkGetPhysicalDeviceProperties(all[i],&p);if(p.vendorID==0x1010){phys=all[i];break;}}
    if(!phys){vkDestroyInstance(inst,nullptr);return false;}
    const char* ex[]={"VK_KHR_external_memory_fd","VK_EXT_external_memory_dma_buf","VK_EXT_image_drm_format_modifier"};
    VkQueueFamilyProperties q[64];n=64;vkGetPhysicalDeviceQueueFamilyProperties(phys,&n,q);
    uint32_t family=0;while(family<n&&(!(q[family].queueFlags&VK_QUEUE_GRAPHICS_BIT)||!q[family].queueCount))family++;
    VkPhysicalDeviceSamplerYcbcrConversionFeatures y{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SAMPLER_YCBCR_CONVERSION_FEATURES};
    VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,&y};vkGetPhysicalDeviceFeatures2(phys,&f2);
    float priority=1;VkDeviceQueueCreateInfo qc{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};qc.queueFamilyIndex=family;qc.queueCount=1;qc.pQueuePriorities=&priority;
    VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,&y};dc.queueCreateInfoCount=1;dc.pQueueCreateInfos=&qc;dc.enabledExtensionCount=3;dc.ppEnabledExtensionNames=ex;
    VkDevice dev=VK_NULL_HANDLE;
    if(family==n||!y.samplerYcbcrConversion||vkCreateDevice(phys,&dc,nullptr,&dev)){vkDestroyInstance(inst,nullptr);return false;}
    VkFormat fmt=msh_yuv::pixelBytes(f)==1?VK_FORMAT_G8_B8R8_2PLANE_420_UNORM:VK_FORMAT_G10X6_B10X6R10X6_2PLANE_420_UNORM_3PACK16;
    uint64_t modifier=0;
    VkImageDrmFormatModifierListCreateInfoEXT list{VK_STRUCTURE_TYPE_IMAGE_DRM_FORMAT_MODIFIER_LIST_CREATE_INFO_EXT};list.drmFormatModifierCount=1;list.pDrmFormatModifiers=&modifier;
    VkExternalMemoryImageCreateInfo ext{VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO};ext.handleTypes=VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT;
    VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,&ext};ci.imageType=VK_IMAGE_TYPE_2D;ci.format=fmt;ci.extent={w,h,1};ci.mipLevels=ci.arrayLayers=1;ci.samples=VK_SAMPLE_COUNT_1_BIT;ci.sharingMode=VK_SHARING_MODE_EXCLUSIVE;ci.initialLayout=VK_IMAGE_LAYOUT_UNDEFINED;
    const VkImageUsageFlags uses[]={VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT,VK_IMAGE_USAGE_SAMPLED_BIT};
    bool ok=false;
    for(auto use:uses)for(uint32_t mode=1;mode<=2&&!ok;mode++){
        ci.usage=use;ci.tiling=mode==1?VK_IMAGE_TILING_DRM_FORMAT_MODIFIER_EXT:VK_IMAGE_TILING_LINEAR;ext.pNext=mode==1?&list:nullptr;
        VkPhysicalDeviceExternalImageFormatInfo e{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_IMAGE_FORMAT_INFO};e.handleType=VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT;
        VkPhysicalDeviceImageDrmFormatModifierInfoEXT dm{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_DRM_FORMAT_MODIFIER_INFO_EXT,&e};dm.drmFormatModifier=0;dm.sharingMode=VK_SHARING_MODE_EXCLUSIVE;
        VkPhysicalDeviceImageFormatInfo2 fi{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2,mode==1?(const void*)&dm:(const void*)&e};fi.format=fmt;fi.type=ci.imageType;fi.tiling=ci.tiling;fi.usage=ci.usage;
        VkExternalImageFormatProperties ep{VK_STRUCTURE_TYPE_EXTERNAL_IMAGE_FORMAT_PROPERTIES};VkImageFormatProperties2 fp{VK_STRUCTURE_TYPE_IMAGE_FORMAT_PROPERTIES_2,&ep};
        if(vkGetPhysicalDeviceImageFormatProperties2(phys,&fi,&fp)||!(ep.externalMemoryProperties.externalMemoryFeatures&VK_EXTERNAL_MEMORY_FEATURE_IMPORTABLE_BIT)||w>fp.imageFormatProperties.maxExtent.width||h>fp.imageFormatProperties.maxExtent.height)continue;
        VkImage img=VK_NULL_HANDLE;r=vkCreateImage(dev,&ci,nullptr,&img);if(r)continue;
        VkImageSubresource a{mode==1?VK_IMAGE_ASPECT_MEMORY_PLANE_0_BIT_EXT:VK_IMAGE_ASPECT_PLANE_0_BIT,0,0},b{mode==1?VK_IMAGE_ASPECT_MEMORY_PLANE_1_BIT_EXT:VK_IMAGE_ASPECT_PLANE_1_BIT,0,0};
        VkSubresourceLayout p0{},p1{};vkGetImageSubresourceLayout(dev,img,&a,&p0);vkGetImageSubresourceLayout(dev,img,&b,&p1);
        VkMemoryRequirements req{};vkGetImageMemoryRequirements(dev,img,&req);vkDestroyImage(dev,img,nullptr);
        msh_yuv::Layout candidate{(uint32_t)p0.rowPitch,mode,p1.offset,req.size};
        if(p0.offset||p0.rowPitch>UINT32_MAX||p0.rowPitch!=p1.rowPitch||!msh_yuv::valid(candidate,w,h,f))continue;
        if(mode==1){
            VkSubresourceLayout planes[2]{};planes[0].rowPitch=p0.rowPitch;planes[1].rowPitch=p1.rowPitch;planes[1].offset=p1.offset;
            VkImageDrmFormatModifierExplicitCreateInfoEXT explicitLayout{VK_STRUCTURE_TYPE_IMAGE_DRM_FORMAT_MODIFIER_EXPLICIT_CREATE_INFO_EXT};explicitLayout.drmFormatModifier=0;explicitLayout.drmFormatModifierPlaneCount=2;explicitLayout.pPlaneLayouts=planes;
            ext.pNext=&explicitLayout;
            r=vkCreateImage(dev,&ci,nullptr,&img);ext.pNext=&list;
            if(r)continue;
            vkGetImageMemoryRequirements(dev,img,&req);vkDestroyImage(dev,img,nullptr);
            if(req.size>candidate.size)candidate.size=req.size;
            if(!msh_yuv::valid(candidate,w,h,f))continue;
        }
        out=candidate;ok=true;
    }
    vkDestroyDevice(dev,nullptr);vkDestroyInstance(inst,nullptr);
    return ok;
}
struct Entry{uint32_t w,h,f;bool occupied,ok;msh_yuv::Layout l;};
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
static Entry cache[64];static unsigned next;
}
extern "C" __attribute__((visibility("default"))) bool pixel_yuv_layout(uint32_t w,uint32_t h,uint32_t f,uint32_t*stride,uint32_t*mode,uint64_t*uv,uint64_t*size){
    using namespace msh_yuv_native;
    if(!msh_yuv::format(f)||!w||!h||w>8192||h>8192||!stride||!mode||!uv||!size)return false;
    // NV12/NV21 have identical layout; same for the two ten-bit orders.
    f=msh_yuv::pixelBytes(f)==1?24:35;
    pthread_mutex_lock(&lock);
    Entry* e=nullptr;for(auto&x:cache)if(x.occupied&&x.w==w&&x.h==h&&x.f==f){e=&x;break;}
    if(!e){e=&cache[next++%64];*e=Entry{w,h,f,true,false,{}};e->ok=query(w,h,f,e->l);
        __android_log_print(e->ok?ANDROID_LOG_INFO:ANDROID_LOG_WARN,"PixelVk","YUV layout %ux%u fmt %u: %s stride %u uv %llu size %llu mode %u",w,h,f,e->ok?"accepted":"unavailable",e->l.stride,(unsigned long long)e->l.uv,(unsigned long long)e->l.size,e->l.mode);}
    bool ok=e->ok;if(ok){*stride=e->l.stride;*mode=e->l.mode;*uv=e->l.uv;*size=e->l.size;}
    pthread_mutex_unlock(&lock);return ok;
}
