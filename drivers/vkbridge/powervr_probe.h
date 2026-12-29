#pragma once
#include "powervr_image_probe.h"
#include <sys/ioctl.h>
// An isolated real GPU test, before the guest runtime is started.
// No unsupported extensions are enabled or fabricated.
namespace msh_pvr {
struct DmaHeapAllocation {uint64_t bytes;uint32_t fd,fdFlags;uint64_t heapFlags;};
static int probeDmaHeap(VkDeviceSize bytes){
    int heap=open("/dev/dma_heap/system",O_RDONLY|O_CLOEXEC);
    if(heap<0)return -1;
    const long page=sysconf(_SC_PAGESIZE);
    if(page<=0||bytes>SIZE_MAX-size_t(page)){close(heap);return -1;}
    DmaHeapAllocation request{(bytes+page-1)/page*page,0,O_RDWR|O_CLOEXEC,0};
    int result=ioctl(heap,_IOWR('H',0,DmaHeapAllocation),&request);
    close(heap);
    return result<0?-1:int(request.fd);
}
static bool dmaCpuSync(int fd,uint64_t flags){
    int result;
    do result=ioctl(fd,_IOW('b',0,uint64_t),&flags);while(result<0&&(errno==EINTR||errno==EAGAIN));
    return result==0;
}
static int probe(bool dma=false){
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion=VK_API_VERSION_1_1;
    VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ci.pApplicationInfo=&app;
    VkInstance inst=VK_NULL_HANDLE;
    if(vkCreateInstance(&ci,nullptr,&inst)){puts("Vulkan instance failed");return 2;}
    uint32_t n=0;
    if(vkEnumeratePhysicalDevices(inst,&n,nullptr)||!n||n>64)return 2;
    std::vector<VkPhysicalDevice> list(n);
    if(vkEnumeratePhysicalDevices(inst,&n,list.data()))return 2;
    VkPhysicalDevice gpu=VK_NULL_HANDLE;
    VkPhysicalDeviceProperties p{};
    for(auto g:list){vkGetPhysicalDeviceProperties(g,&p);if(isVendor(p.vendorID)){gpu=g;break;}}
    if(!gpu){puts("No Imagination Vulkan physical device");return 2;}
    printf("GPU: %s vendor=%x driver=%x API=%u.%u\n",p.deviceName,p.vendorID,p.driverVersion,VK_VERSION_MAJOR(p.apiVersion),VK_VERSION_MINOR(p.apiVersion));
    uint32_t ec=0;
    if(vkEnumerateDeviceExtensionProperties(gpu,nullptr,&ec,nullptr)||ec>4096)return 2;
    std::vector<VkExtensionProperties> ex(ec);
    if(vkEnumerateDeviceExtensionProperties(gpu,nullptr,&ec,ex.data()))return 2;
    auto has=[&](const char* s){for(uint32_t i=0;i<ec;i++)if(!strcmp(s,ex[i].extensionName))return true;return false;};
    const char* required[]={"VK_KHR_external_memory_fd","VK_EXT_external_memory_dma_buf","VK_EXT_image_drm_format_modifier",
        "VK_KHR_external_semaphore_fd","VK_KHR_external_fence_fd","VK_KHR_push_descriptor"};
    bool bridge=true;
    for(auto s:required){bool ok=has(s);printf("%s: %s\n",s,ok?"yes":"NO");bridge&=ok;}
    printf("AHardwareBuffer: %s\n",has("VK_ANDROID_external_memory_android_hardware_buffer")?"yes":"no");
    printf("external host pointer: %s\n",has("VK_EXT_external_memory_host")?"yes":"no");
    bool roaa=false;
    printf("VK_EXT_rasterization_order_attachment_access: %s\n",has("VK_EXT_rasterization_order_attachment_access")?"yes":"NO");
    if(has("VK_EXT_rasterization_order_attachment_access")){
        VkPhysicalDeviceRasterizationOrderAttachmentAccessFeaturesEXT ro{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RASTERIZATION_ORDER_ATTACHMENT_ACCESS_FEATURES_EXT};
        VkPhysicalDeviceFeatures2 f{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,&ro};
        vkGetPhysicalDeviceFeatures2(gpu,&f);
        roaa=ro.rasterizationOrderColorAttachmentAccess==VK_TRUE;
    }
    printf("ROAA feature: %s\n",roaa?"yes":"NO");
    VkPhysicalDeviceMemoryProperties mp{};vkGetPhysicalDeviceMemoryProperties(gpu,&mp);
    for(uint32_t i=0;i<mp.memoryTypeCount;i++)printf("memory type %u flags=%x heap=%u\n",i,mp.memoryTypes[i].propertyFlags,mp.memoryTypes[i].heapIndex);
    fflush(stdout);
    // Verify actual GPU work using a graphics queue, a transfer fill and CPU readback.
    uint32_t nq=0;vkGetPhysicalDeviceQueueFamilyProperties(gpu,&nq,nullptr);
    if(!nq||nq>256)return 2;
    std::vector<VkQueueFamilyProperties> qp(nq);
    vkGetPhysicalDeviceQueueFamilyProperties(gpu,&nq,qp.data());
    uint32_t family=UINT32_MAX;
    for(uint32_t i=0;i<nq;i++)if(qp[i].queueCount&&(qp[i].queueFlags&VK_QUEUE_GRAPHICS_BIT)){family=i;break;}
    if(family==UINT32_MAX)return 2;
    float priority=1.f;
    VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qi.queueFamilyIndex=family;qi.queueCount=1;qi.pQueuePriorities=&priority;
    VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};dc.queueCreateInfoCount=1;dc.pQueueCreateInfos=&qi;
    std::vector<const char*> enabled;
    bool foreign=has("VK_EXT_queue_family_foreign");
    if(bridge){for(auto s:required)enabled.push_back(s);if(foreign)enabled.push_back("VK_EXT_queue_family_foreign");}
    dc.enabledExtensionCount=enabled.size();dc.ppEnabledExtensionNames=enabled.data();
    VkDevice d=VK_NULL_HANDLE;if(vkCreateDevice(gpu,&dc,nullptr,&d))return 2;
    VkQueue q;vkGetDeviceQueue(d,family,0,&q);
    VkBufferCreateInfo bc{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};bc.size=4096;bc.usage=VK_BUFFER_USAGE_TRANSFER_DST_BIT|(dma?VK_BUFFER_USAGE_TRANSFER_SRC_BIT:0);bc.sharingMode=VK_SHARING_MODE_EXCLUSIVE;
    const auto dmaType=VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT;
    VkExternalMemoryBufferCreateInfo external{VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO,nullptr,dmaType};
    if(dma){
        VkPhysicalDeviceExternalBufferInfo info{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_BUFFER_INFO,nullptr,0,bc.usage,dmaType};
        VkExternalBufferProperties result{VK_STRUCTURE_TYPE_EXTERNAL_BUFFER_PROPERTIES};
        vkGetPhysicalDeviceExternalBufferProperties(gpu,&info,&result);
        if(!bridge||!(result.externalMemoryProperties.externalMemoryFeatures&VK_EXTERNAL_MEMORY_FEATURE_IMPORTABLE_BIT)){
            puts("DMA-BUF buffer import unavailable");return 3;
        }
        bc.pNext=&external;
    }
    VkBuffer b=VK_NULL_HANDLE;if(vkCreateBuffer(d,&bc,nullptr,&b))return 2;
    VkMemoryRequirements mr{};vkGetBufferMemoryRequirements(d,b,&mr);
    int dmaFd=-1,driverFd=-1;
    VkMemoryDedicatedAllocateInfo dedicated{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO,nullptr,VK_NULL_HANDLE,b};
    VkImportMemoryFdInfoKHR imported{VK_STRUCTURE_TYPE_IMPORT_MEMORY_FD_INFO_KHR,&dedicated,dmaType,-1};
    if(dma){
        dmaFd=probeDmaHeap(mr.size);
        if(dmaFd<0){puts("DMA heap unavailable to Android app");return 3;}
        auto properties=(PFN_vkGetMemoryFdPropertiesKHR)vkGetDeviceProcAddr(d,"vkGetMemoryFdPropertiesKHR");
        VkMemoryFdPropertiesKHR supported{VK_STRUCTURE_TYPE_MEMORY_FD_PROPERTIES_KHR};
        if(!properties||properties(d,dmaType,dmaFd,&supported)){puts("DMA-BUF memory properties rejected");return 3;}
        mr.memoryTypeBits&=supported.memoryTypeBits;
        driverFd=fcntl(dmaFd,F_DUPFD_CLOEXEC,3);
        if(driverFd<0)return 3;
        imported.fd=driverFd;
    }
    uint32_t type=UINT32_MAX;
    for(uint32_t i=0;i<mp.memoryTypeCount;i++)if((mr.memoryTypeBits&(1u<<i))&&(dma||(mp.memoryTypes[i].propertyFlags&VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT))){type=i;if(coherentHost(mp.memoryTypes[i].propertyFlags))break;}
    if(type==UINT32_MAX){puts("No host-visible test memory");return 2;}
    VkMemoryAllocateInfo ma{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};ma.allocationSize=mr.size;ma.memoryTypeIndex=type;
    if(dma){
        off_t length=lseek(dmaFd,0,SEEK_END);
        if(length<=0||uint64_t(length)<ma.allocationSize)return 3;
        ma.allocationSize=length;
        ma.pNext=&imported;
    }
    VkDeviceMemory m=VK_NULL_HANDLE;
    if(vkAllocateMemory(d,&ma,nullptr,&m)){
        if(driverFd>=0)close(driverFd);
        return 2;
    }
    if(vkBindBufferMemory(d,b,m,0))return 2;
    void* dmaMapping=nullptr;
    constexpr uint32_t words=1024, copiedWords=384;
    if(dma){
        dmaMapping=mmap(nullptr,4096,PROT_READ|PROT_WRITE,MAP_SHARED,dmaFd,0);
        if(dmaMapping==MAP_FAILED||!dmaCpuSync(dmaFd,2)){
            puts("DMA-BUF CPU write access unavailable");return 3;
        }
        auto* values=static_cast<uint32_t*>(dmaMapping);
        for(uint32_t i=0;i<words;++i)values[i]=i<copiedWords?(0x51f0a600u^i):0;
        if(!dmaCpuSync(dmaFd,6)){
            puts("DMA-BUF CPU write finalization failed");return 3;
        }
    }
    VkCommandPoolCreateInfo pc{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};pc.queueFamilyIndex=family;
    VkCommandPool pool=VK_NULL_HANDLE;if(vkCreateCommandPool(d,&pc,nullptr,&pool))return 2;
    VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};ca.commandPool=pool;ca.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;ca.commandBufferCount=1;
    VkCommandBuffer cmd=VK_NULL_HANDLE;if(vkAllocateCommandBuffers(d,&ca,&cmd))return 2;
    VkCommandBufferBeginInfo cb{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};cb.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if(vkBeginCommandBuffer(cmd,&cb))return 2;
    if(dma){
        VkBufferCopy copy{0,copiedWords*4,copiedWords*4};
        vkCmdCopyBuffer(cmd,b,b,1,&copy);
        vkCmdFillBuffer(cmd,b,2*copiedWords*4,(words-2*copiedWords)*4,0x6b75617au);
    }else vkCmdFillBuffer(cmd,b,0,4096,0x6b75617au);
    VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};mb.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;mb.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&mb,0,nullptr,0,nullptr);
    if(vkEndCommandBuffer(cmd))return 2;
    VkFenceCreateInfo fc{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};VkFence fence=VK_NULL_HANDLE;
    if(vkCreateFence(d,&fc,nullptr,&fence))return 2;
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};si.commandBufferCount=1;si.pCommandBuffers=&cmd;
    if(vkQueueSubmit(q,1,&si,fence)||vkWaitForFences(d,1,&fence,VK_TRUE,5000000000ull)){puts("GPU submission failed or timed out");return 2;}
    void* data=nullptr;
    if(dma){
        data=dmaMapping;
        if(!dmaCpuSync(dmaFd,1))return 3;
    }else if(vkMapMemory(d,m,0,VK_WHOLE_SIZE,0,&data))return 2;
    if(!dma&&!coherentHost(mp.memoryTypes[type].propertyFlags)){
        VkMappedMemoryRange range{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE};range.memory=m;range.size=VK_WHOLE_SIZE;
        if(vkInvalidateMappedMemoryRanges(d,1,&range))return 2;
    }
    bool filled=true;
    for(uint32_t i=0;i<words;++i){
        const uint32_t expected=dma&&i<2*copiedWords?(0x51f0a600u^(i%copiedWords)):0x6b75617au;
        filled&=static_cast<const uint32_t*>(data)[i]==expected;
    }
    if(dma){
        filled=dmaCpuSync(dmaFd,5)&&filled;
        munmap(data,4096);close(dmaFd);
    }else vkUnmapMemory(d,m);
    vkDestroyFence(d,fence,nullptr);vkDestroyCommandPool(d,pool,nullptr);
    vkDestroyBuffer(d,b,nullptr);vkFreeMemory(d,m,nullptr);
    printf("GPU fill/readback: %s\n",filled?"PASS":"FAIL");fflush(stdout);
    if(!filled)return 2;
    if(dma){puts("DMA-BUF CPU write, GPU copy/fill and CPU readback passed");vkDestroyDevice(d,nullptr);vkDestroyInstance(inst,nullptr);return 0;}
    if(!bridge){puts("BLOCKED: required DMA-BUF or synchronization extensions missing");return 3;}
    bool image=imageProbe(gpu,d,q,family,foreign);
    printf("DMA-BUF image + Android CPU readback: %s\n",image?"PASS":"FAIL");fflush(stdout);
    if(!image)return 3;
    vkDestroyDevice(d,nullptr);vkDestroyInstance(inst,nullptr);
    puts("Isolated image path passed");
    return 0;
}
}
