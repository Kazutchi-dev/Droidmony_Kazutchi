// The front of the phone's Vulkan driver. Turnip uses KGSL. Tensor uses Android Vulkan or Lavapipe.
// This file adds what HarmonyOS expects beside it: VK_OHOS_native_buffer and VK_OHOS_external_memory, turned into Linux dma-bufs and sync files.
#define VK_NO_PROTOTYPES
#define VK_ENABLE_BETA_EXTENSIONS
#define VK_USE_PLATFORM_OHOS
#include <vulkan/vulkan.h>
#include <vulkan/vk_icd.h>
#include <pthread.h>
#include "link.h"
extern "C" int HiLogPrint(int type,int level,unsigned domain,const char*tag,const char*fmt,...);
#define LOG(l,...) HiLogPrint(3,l,0xD001400,"mshvk",__VA_ARGS__)
enum { ST_NATIVE_BUFFER=1000453001, ST_SWAPCHAIN_IMAGE=1000453002 }; // VK_OHOS_native_buffer is not in the public headers
struct VkNativeBufferOHOS { VkStructureType sType; const void*pNext; BufferHandle*handle; };
#define API static VKAPI_ATTR
static PFN_vkGetInstanceProcAddr tu_gipa; static PFN_GetPhysicalDeviceProcAddr tu_gpdpa; static PFN_vkGetDeviceProcAddr tu_gdpa; static VkInstance inst; static VkDevice dev0;
// Only enable implicit framebuffer-fetch flags on devices that actually enabled ROAA.
static Lock roLock; static VkDevice roDevices[64];
static bool roEnabled(VkDevice d){ roLock.lock(); bool yes=false; for(auto x:roDevices)yes|=x==d&&d!=VK_NULL_HANDLE; roLock.unlock(); return yes; }
static void roRemember(VkDevice d){ roLock.lock(); for(auto&x:roDevices)if(x==d||!x){ x=d; break; } roLock.unlock(); }
static void roForget(VkDevice d){ roLock.lock(); for(auto&x:roDevices)if(x==d)x=VK_NULL_HANDLE; roLock.unlock(); }
static bool load(){ static bool ok=[]{
  const char *path=msh_gpu::library(gpu_backend());
  if(!path){ LOG(6,"no available GPU driver for this device"); return false; }
  LOG(4,"loading %{public}s", path);
  void*l=dlopen(path,RTLD_NOW|RTLD_LOCAL); if(!l){ LOG(6,"no driver: %{public}s",dlerror()); return false; } tu_gipa=(PFN_vkGetInstanceProcAddr)dlsym(l,"vk_icdGetInstanceProcAddr"); tu_gpdpa=(PFN_GetPhysicalDeviceProcAddr)dlsym(l,"vk_icdGetPhysicalDeviceProcAddr"); auto neg=(VkResult(*)(u32*))dlsym(l,"vk_icdNegotiateLoaderICDInterfaceVersion"); u32 v=5; if(neg)neg(&v); return tu_gipa!=nullptr; }(); return ok; }
#define I(n) ((PFN_##n)tu_gipa(inst,#n))                                                        // the driver's own function
#define D(n) ([]{ static PFN_##n f; if(!f)f=(PFN_##n)tu_gdpa(dev0,#n); return f; }())
static const VkBaseInStructure*find(const void*p,int t){ for(auto*s=(const VkBaseInStructure*)p;s;s=s->pNext)if((int)s->sType==t)return s; return nullptr; }
// a chain without what only HarmonyOS knows. The structures belong to the caller, so the links are put back afterwards
struct Without { struct { VkBaseInStructure*at; const VkBaseInStructure*was; } u[16]; int n=0; const void*head; Without(const void*p){ head=p; VkBaseInStructure*prev=nullptr; for(auto*s=(VkBaseInStructure*)p;s;s=(VkBaseInStructure*)s->pNext){ int t=(int)s->sType; bool ours=t==ST_NATIVE_BUFFER||t==ST_SWAPCHAIN_IMAGE||(t>=1000452000&&t<1000453000)||t==VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO||t==VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO||t==VK_STRUCTURE_TYPE_EXTERNAL_FORMAT_OHOS||t==VK_STRUCTURE_TYPE_IMPORT_NATIVE_BUFFER_INFO_OHOS; if(!ours){ prev=s; continue; } if(!prev)head=s->pNext; else if(n<16){ u[n++]={prev,prev->pNext}; prev->pNext=s->pNext; } } } ~Without(){ while(n)n--,u[n].at->pNext=u[n].was; } };
// ---- what has to be remembered about a picture ----
struct Pic { u64 h; int fmt; VkDeviceMemory own; Pic*next; }; static Pic*pics[1024]; static Lock pl; static u32 slot(u64 h){ return (h>>4^h>>14)&1023; }
static void pic_add(u64 h,int fmt,VkDeviceMemory own){ Pic*p=(Pic*)calloc(1,sizeof(Pic)); p->h=h; p->fmt=fmt; p->own=own; pl.lock(); p->next=pics[slot(h)]; pics[slot(h)]=p; pl.unlock(); }
static bool pic_get(u64 h,Pic*o,bool take=false){ pl.lock(); for(Pic**p=&pics[slot(h)];*p;p=&(*p)->next)if((*p)->h==h){ Pic*q=*p; *o=*q; if(take){ *p=q->next; free(q); } pl.unlock(); return true; } pl.unlock(); return false; }
static VkFormat vkfmt(int f){ switch(f){ case 3:return VK_FORMAT_R5G6B5_UNORM_PACK16; case 11:case 12:return VK_FORMAT_R8G8B8A8_UNORM; case 13:return VK_FORMAT_R8G8B8_UNORM; case 19:case 20:return VK_FORMAT_B8G8R8A8_UNORM; case 34:return VK_FORMAT_A2B10G10R10_UNORM_PACK32; case 39:return VK_FORMAT_R16G16B16A16_SFLOAT; case 24:case 25:return VK_FORMAT_G8_B8R8_2PLANE_420_UNORM; case 35:case 36:return VK_FORMAT_G10X6_B10X6R10X6_2PLANE_420_UNORM_3PACK16; } return VK_FORMAT_UNDEFINED; }
static u32 pixel(VkFormat f){ switch((int)f){ case VK_FORMAT_R8_UNORM:return 1; case VK_FORMAT_R5G6B5_UNORM_PACK16:case VK_FORMAT_R8G8_UNORM:return 2; case VK_FORMAT_R8G8B8_UNORM:return 3; case VK_FORMAT_R16G16B16A16_SFLOAT:case VK_FORMAT_R16G16B16A16_UNORM:return 8; } return 4; }
static int ext_of(const void*p){ auto*e=(const VkExternalFormatOHOS*)find(p,VK_STRUCTURE_TYPE_EXTERNAL_FORMAT_OHOS); return e?(int)e->externalFormat:0; }
typedef BufferHandle*(*gethandle_t)(const void*); static BufferHandle*handle_of(const void*b){ static gethandle_t f; if(!f){ f=(gethandle_t)dlsym(RTLD_DEFAULT,"OH_NativeBuffer_GetBufferHandle"); if(!f)if(void*l=dlopen("libsurface.z.so",RTLD_NOW))f=(gethandle_t)dlsym(l,"OH_NativeBuffer_GetBufferHandle"); } return f?f(b):nullptr; }
// ---- memory: a HarmonyOS buffer is a dma-buf ----
static u32 fd_types(VkDevice d,int fd){ VkMemoryFdPropertiesKHR p={VK_STRUCTURE_TYPE_MEMORY_FD_PROPERTIES_KHR,nullptr,0}; auto f=D(vkGetMemoryFdPropertiesKHR); return f&&!f(d,VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT,fd,&p)?p.memoryTypeBits:0; }
static VkResult import(VkDevice d,int fd,const void*next,VkDeviceMemory*o,VkImage image=VK_NULL_HANDLE){
  off_t n=lseek(fd,0,SEEK_END); u32 bits=fd_types(d,fd);
  auto*existing=(const VkMemoryDedicatedAllocateInfo*)find(next,VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO);
  if(!image&&existing)image=existing->image;
  if(image){
    VkMemoryRequirements req{};
    D(vkGetImageMemoryRequirements)(d,image,&req);
    if(n<=0||(u64)n<req.size)return VK_ERROR_INVALID_EXTERNAL_HANDLE;
    bits&=req.memoryTypeBits;
  }
  VkMemoryDedicatedAllocateInfo dedicated{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO,next,image,VK_NULL_HANDLE};
  if(image&&!existing&&gpu_backend()==msh_gpu::Backend::Android)next=&dedicated;
  int c=fcntl(fd,F_DUPFD_CLOEXEC,0); if(n<=0||!bits||c<0){ if(c>=0)close(c); return VK_ERROR_INVALID_EXTERNAL_HANDLE; } VkImportMemoryFdInfoKHR im={VK_STRUCTURE_TYPE_IMPORT_MEMORY_FD_INFO_KHR,next,VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT,c}; VkMemoryAllocateInfo a={VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,&im,(VkDeviceSize)n,(u32)__builtin_ctz(bits)}; VkResult r=D(vkAllocateMemory)(d,&a,nullptr,o); if(r){ close(c); LOG(6,"import of %{public}lld bytes: %{public}d",(long long)n,r); } return r; }
API VkResult x_vkAllocateMemory(VkDevice d,const VkMemoryAllocateInfo*a,const VkAllocationCallbacks*c,VkDeviceMemory*o){ if(auto*im=(const VkImportNativeBufferInfoOHOS*)find(a->pNext,VK_STRUCTURE_TYPE_IMPORT_NATIVE_BUFFER_INFO_OHOS)){ BufferHandle*h=handle_of(im->buffer); if(!h)return VK_ERROR_INVALID_EXTERNAL_HANDLE; Without w(a->pNext); return import(d,h->fd,w.head,o); } Without w(a->pNext); VkMemoryAllocateInfo k=*a; k.pNext=w.head; return D(vkAllocateMemory)(d,&k,c,o); }
// ---- pictures ----
// A picture for a HarmonyOS buffer that is only named when the memory comes: its rows are those of the buffer this thread asked about just before
static __thread struct { int w,h; u32 stride,mode; u64 uv; } asked;
API VkResult x_vkCreateImage(VkDevice d,const VkImageCreateInfo*ci,const VkAllocationCallbacks*c,VkImage*o){ auto*nb=(const VkNativeBufferOHOS*)find(ci->pNext,ST_NATIVE_BUFFER); auto*ex=(const VkExternalMemoryImageCreateInfo*)find(ci->pNext,VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO); int ext=ext_of(ci->pNext); bool shared=nb||ext||(ex&&ex->handleTypes)||find(ci->pNext,ST_SWAPCHAIN_IMAGE); if(!shared)return D(vkCreateImage)(d,ci,c,o);
  const BufferHandle*h=nb?nb->handle:nullptr; VkImageCreateInfo k=*ci; int fmt=h?h->format:ext; if(k.format==VK_FORMAT_UNDEFINED)k.format=vkfmt(fmt); bool yuv=k.format==VK_FORMAT_G8_B8R8_2PLANE_420_UNORM||k.format==VK_FORMAT_G10X6_B10X6R10X6_2PLANE_420_UNORM_3PACK16;
  u32 px=yuv?(k.format==VK_FORMAT_G8_B8R8_2PLANE_420_UNORM?1:2):pixel(k.format);
  bool prior=asked.w==(int)k.extent.width&&asked.h==(int)k.extent.height&&asked.stride>=k.extent.width*px;
  u64 st=h?(u64)h->stride:prior?asked.stride:yuv?(k.extent.width*px+255)&~255ull:d_row(k.extent.width*px,px);
  u32 mode=0; u64 uv=msh_yuv::legacyOffset((u32)st,k.extent.height);
  if(yuv){
    if(h){mode=yuv_mode(*h);uv=yuv_offset(*h);}
    else if(prior){mode=asked.mode;uv=asked.uv;}
    else {msh_yuv::Layout layout{};if(pvr_yuv_layout(k.extent.width,k.extent.height,px==1?24:35,layout)){st=layout.stride;uv=layout.uv;mode=layout.mode;}}
  }
  VkSubresourceLayout pls[2]; memset(pls,0,sizeof pls); pls[0].rowPitch=pls[1].rowPitch=st; pls[1].offset=uv;
  Without w(ci->pNext); VkImageDrmFormatModifierExplicitCreateInfoEXT m={VK_STRUCTURE_TYPE_IMAGE_DRM_FORMAT_MODIFIER_EXPLICIT_CREATE_INFO_EXT,w.head,0,yuv?2u:1u,pls}; VkExternalMemoryImageCreateInfo e={VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO,&m,VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT}; k.pNext=&e; k.tiling=VK_IMAGE_TILING_DRM_FORMAT_MODIFIER_EXT;
  if(yuv&&mode==2){e.pNext=w.head;k.tiling=VK_IMAGE_TILING_LINEAR;}
  VkResult r=D(vkCreateImage)(d,&k,c,o);
  if((r==VK_ERROR_FORMAT_NOT_SUPPORTED||r==VK_ERROR_INVALID_DRM_FORMAT_MODIFIER_PLANE_LAYOUT_EXT)&&
     gpu_backend()==msh_gpu::Backend::Android&&k.tiling==VK_IMAGE_TILING_DRM_FORMAT_MODIFIER_EXT&&
     !(k.flags&(VK_IMAGE_CREATE_DISJOINT_BIT|VK_IMAGE_CREATE_SPARSE_BINDING_BIT))&&
     k.imageType==VK_IMAGE_TYPE_2D&&k.mipLevels==1&&k.arrayLayers==1&&k.samples==VK_SAMPLE_COUNT_1_BIT){
    e.pNext=w.head;k.tiling=VK_IMAGE_TILING_LINEAR;
    r=D(vkCreateImage)(d,&k,c,o);
  }
  if(!r&&k.tiling==VK_IMAGE_TILING_LINEAR){
    VkImageSubresource a{yuv?VK_IMAGE_ASPECT_PLANE_0_BIT:VK_IMAGE_ASPECT_COLOR_BIT,0,0},b{VK_IMAGE_ASPECT_PLANE_1_BIT,0,0};
    VkSubresourceLayout p0{},p1{};D(vkGetImageSubresourceLayout)(d,*o,&a,&p0);if(yuv)D(vkGetImageSubresourceLayout)(d,*o,&b,&p1);
    if(p0.offset||p0.rowPitch!=st||(yuv&&(p1.rowPitch!=st||p1.offset!=uv))){D(vkDestroyImage)(d,*o,c);*o=VK_NULL_HANDLE;r=VK_ERROR_INVALID_DRM_FORMAT_MODIFIER_PLANE_LAYOUT_EXT;}
  }
  if(r){ LOG(6,"picture %{public}ux%{public}u format %{public}d stride %{public}llu uv %{public}llu mode %{public}u usage %{public}x flags %{public}x: %{public}d",k.extent.width,k.extent.height,k.format,(unsigned long long)st,(unsigned long long)uv,mode,k.usage,k.flags,r); return r; }
  VkDeviceMemory own=VK_NULL_HANDLE; if(h&&h->fd>=0){ r=import(d,h->fd,nullptr,&own,*o); if(!r)r=D(vkBindImageMemory)(d,*o,own,0); if(r){ D(vkDestroyImage)(d,*o,c); if(own)D(vkFreeMemory)(d,own,nullptr); return r; } } pic_add((u64)*o,fmt,own); return VK_SUCCESS; }
API void x_vkDestroyImage(VkDevice d,VkImage i,const VkAllocationCallbacks*c){ Pic p={}; bool k=i&&pic_get((u64)i,&p,true); D(vkDestroyImage)(d,i,c); if(k&&p.own)D(vkFreeMemory)(d,p.own,nullptr); }
API VkResult x_vkBindImageMemory2(VkDevice d,u32 n,const VkBindImageMemoryInfo*b){ for(u32 i=0;i<n;i++){ auto*nb=(const VkNativeBufferOHOS*)find(b[i].pNext,ST_NATIVE_BUFFER); Pic p={}; if(nb&&nb->handle){ if(pic_get((u64)b[i].image,&p)&&p.own)continue; VkDeviceMemory m=VK_NULL_HANDLE; VkResult r=import(d,nb->handle->fd,nullptr,&m,b[i].image); if(!r)r=D(vkBindImageMemory)(d,b[i].image,m,0); if(r){ if(m)D(vkFreeMemory)(d,m,nullptr); return r; } pic_get((u64)b[i].image,&p,true); pic_add((u64)b[i].image,p.fmt?p.fmt:nb->handle->format,m); continue; } if(!b[i].memory)continue; if(VkResult r=D(vkBindImageMemory2)(d,1,b+i))return r; } return VK_SUCCESS; }
API VkResult x_vkCreateImageView(VkDevice d,const VkImageViewCreateInfo*c,const VkAllocationCallbacks*a,VkImageView*o){ VkImageViewCreateInfo v=*c; Pic p={}; if(v.format==VK_FORMAT_UNDEFINED&&pic_get((u64)v.image,&p))v.format=vkfmt(p.fmt); return D(vkCreateImageView)(d,&v,a,o); }
// 25 and 36 are HarmonyOS' formats with red-difference first (NV21, what cameras give); Vulkan only knows the other order, so the two are exchanged here
API VkResult x_vkCreateSamplerYcbcrConversion(VkDevice d,const VkSamplerYcbcrConversionCreateInfo*c,const VkAllocationCallbacks*a,VkSamplerYcbcrConversion*o){ VkSamplerYcbcrConversionCreateInfo v=*c; int e=ext_of(c->pNext); Without w(c->pNext); if(v.format==VK_FORMAT_UNDEFINED)v.format=vkfmt(e?e:24); if(e==25||e==36){ v.components.r=VK_COMPONENT_SWIZZLE_B; v.components.b=VK_COMPONENT_SWIZZLE_R; } v.pNext=w.head; return D(vkCreateSamplerYcbcrConversion)(d,&v,a,o); }
API VkResult x_vkGetPhysicalDeviceImageFormatProperties2(VkPhysicalDevice p,const VkPhysicalDeviceImageFormatInfo2*i,VkImageFormatProperties2*o){ auto*e=(const VkPhysicalDeviceExternalImageFormatInfo*)find(i->pNext,VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_IMAGE_FORMAT_INFO); bool ohos=e&&e->handleType==VK_EXTERNAL_MEMORY_HANDLE_TYPE_OH_NATIVE_BUFFER_BIT_OHOS; if(!ohos)return I(vkGetPhysicalDeviceImageFormatProperties2)(p,i,o); VkPhysicalDeviceImageFormatInfo2 k=*i; k.pNext=nullptr; VkResult r=I(vkGetPhysicalDeviceImageFormatProperties2)(p,&k,o); if(!r){ if(auto*x=(VkExternalImageFormatProperties*)find(o->pNext,VK_STRUCTURE_TYPE_EXTERNAL_IMAGE_FORMAT_PROPERTIES))x->externalMemoryProperties={VK_EXTERNAL_MEMORY_FEATURE_DEDICATED_ONLY_BIT|VK_EXTERNAL_MEMORY_FEATURE_IMPORTABLE_BIT,(VkExternalMemoryHandleTypeFlags)e->handleType,(VkExternalMemoryHandleTypeFlags)e->handleType}; if(auto*u=(VkNativeBufferUsageOHOS*)find(o->pNext,VK_STRUCTURE_TYPE_NATIVE_BUFFER_USAGE_OHOS))u->OHOSNativeBufferUsage=0x300; } return r; }
// ---- HarmonyOS' own entries ----
API VkResult x_vkGetNativeBufferPropertiesOHOS(VkDevice d,const OH_NativeBuffer*b,VkNativeBufferPropertiesOHOS*o){ BufferHandle*h=handle_of(b); if(!h||h->fd<0)return VK_ERROR_INVALID_EXTERNAL_HANDLE; o->allocationSize=(VkDeviceSize)lseek(h->fd,0,SEEK_END); o->memoryTypeBits=fd_types(d,h->fd); asked={h->width,h->height,(u32)h->stride,yuv_mode(*h),yuv_offset(*h)}; if(auto*f=(VkNativeBufferFormatPropertiesOHOS*)find(o->pNext,VK_STRUCTURE_TYPE_NATIVE_BUFFER_FORMAT_PROPERTIES_OHOS)){ int m=h->format; bool yuv=m==24||m==25||m==35||m==36; f->format=yuv?VK_FORMAT_UNDEFINED:vkfmt(m); f->externalFormat=f->format==VK_FORMAT_UNDEFINED?(u64)m:0;
  f->formatFeatures=VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT|VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT|VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT|VK_FORMAT_FEATURE_BLIT_SRC_BIT|VK_FORMAT_FEATURE_BLIT_DST_BIT|VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT|VK_FORMAT_FEATURE_TRANSFER_SRC_BIT|VK_FORMAT_FEATURE_TRANSFER_DST_BIT|(yuv?VK_FORMAT_FEATURE_MIDPOINT_CHROMA_SAMPLES_BIT|VK_FORMAT_FEATURE_SAMPLED_IMAGE_YCBCR_CONVERSION_LINEAR_FILTER_BIT:0);
  f->samplerYcbcrConversionComponents={}; // a colour conversion on a picture that is not video makes HarmonyOS throw the picture away
  f->suggestedYcbcrModel=yuv?VK_SAMPLER_YCBCR_MODEL_CONVERSION_YCBCR_709:VK_SAMPLER_YCBCR_MODEL_CONVERSION_RGB_IDENTITY; f->suggestedYcbcrRange=yuv?VK_SAMPLER_YCBCR_RANGE_ITU_NARROW:VK_SAMPLER_YCBCR_RANGE_ITU_FULL; f->suggestedXChromaOffset=f->suggestedYChromaOffset=yuv?VK_CHROMA_LOCATION_MIDPOINT:VK_CHROMA_LOCATION_COSITED_EVEN; } return o->memoryTypeBits?VK_SUCCESS:VK_ERROR_INVALID_EXTERNAL_HANDLE; }
API VkResult x_vkGetMemoryNativeBufferOHOS(VkDevice,const VkMemoryGetNativeBufferInfoOHOS*,OH_NativeBuffer**){ return VK_ERROR_FEATURE_NOT_PRESENT; }
API VkResult x_vkGetSwapchainGrallocUsageOHOS(VkDevice,VkFormat,VkImageUsageFlags,u64*u){ *u=0x100|0x200|8; return VK_SUCCESS; }
API VkResult x_vkAcquireImageOHOS(VkDevice d,VkImage,int fd,VkSemaphore s,VkFence f){ VkResult r=VK_SUCCESS; if(!s&&!f){ if(fd>=0){ pollfd p={fd,POLLIN,0}; poll(&p,1,3000); close(fd); } return r; } int g=s&&f&&fd>=0?fcntl(fd,F_DUPFD_CLOEXEC,0):fd; if(s&&f&&fd>=0&&g<0){close(fd);return VK_ERROR_TOO_MANY_OBJECTS;}
  if(s){ VkImportSemaphoreFdInfoKHR i={VK_STRUCTURE_TYPE_IMPORT_SEMAPHORE_FD_INFO_KHR,nullptr,s,VK_SEMAPHORE_IMPORT_TEMPORARY_BIT,VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_SYNC_FD_BIT,g}; r=D(vkImportSemaphoreFdKHR)(d,&i); if(r&&g>=0)close(g); } if(f){ int q=s?fd:g; VkImportFenceFdInfoKHR i={VK_STRUCTURE_TYPE_IMPORT_FENCE_FD_INFO_KHR,nullptr,f,VK_FENCE_IMPORT_TEMPORARY_BIT,VK_EXTERNAL_FENCE_HANDLE_TYPE_SYNC_FD_BIT,q}; VkResult z=D(vkImportFenceFdKHR)(d,&i); if(z&&q>=0)close(q); if(!r)r=z; } return r; }
// Queue ownership adapted from lijy91's NarYuki/Droidmony PR #51.
struct ReleaseQueue {
  VkDevice device;
  VkQueue queue;
  ReleaseQueue* next;
  VkSemaphore ring[32];
  u32 at;
  VkResult exportError;
  PFN_vkQueueSubmit submit;
  PFN_vkCreateSemaphore create;
  PFN_vkGetSemaphoreFdKHR exportFd;
};
static Lock queueLock;
static ReleaseQueue* releaseQueues;
static void rememberQueue(VkDevice device,VkQueue queue){
  if(!queue)return;
  auto submit=(PFN_vkQueueSubmit)tu_gdpa(device,"vkQueueSubmit");
  auto create=(PFN_vkCreateSemaphore)tu_gdpa(device,"vkCreateSemaphore");
  auto exportFd=(PFN_vkGetSemaphoreFdKHR)tu_gdpa(device,"vkGetSemaphoreFdKHR");
  queueLock.lock();
  for(auto* entry=releaseQueues;entry;entry=entry->next)
    if(entry->queue==queue){queueLock.unlock();return;}
  auto* entry=(ReleaseQueue*)calloc(1,sizeof(ReleaseQueue));
  if(entry){entry->device=device;entry->queue=queue;entry->submit=submit;entry->create=create;entry->exportFd=exportFd;entry->next=releaseQueues;releaseQueues=entry;}
  queueLock.unlock();
}
API void x_vkGetDeviceQueue(VkDevice d,u32 family,u32 index,VkQueue* q){
  ((PFN_vkGetDeviceQueue)tu_gdpa(d,"vkGetDeviceQueue"))(d,family,index,q);
  rememberQueue(d,*q);
}
API void x_vkGetDeviceQueue2(VkDevice d,const VkDeviceQueueInfo2* info,VkQueue* q){
  ((PFN_vkGetDeviceQueue2)tu_gdpa(d,"vkGetDeviceQueue2"))(d,info,q);
  rememberQueue(d,*q);
}
static void releaseDeviceQueues(VkDevice d){
  queueLock.lock();
  auto** link=&releaseQueues;
  ReleaseQueue* retired=nullptr;
  while(*link){
    auto* entry=*link;
    if(entry->device!=d){link=&entry->next;continue;}
    *link=entry->next;entry->next=retired;retired=entry;
  }
  queueLock.unlock();
  auto destroy=(PFN_vkDestroySemaphore)tu_gdpa(d,"vkDestroySemaphore");
  while(retired){
    auto* entry=retired;retired=entry->next;
    for(auto signal:entry->ring)if(signal)destroy(d,signal,nullptr);
    free(entry);
  }
}
API VkResult x_vkQueueSignalReleaseImageOHOS(VkQueue q,u32 n,const VkSemaphore*w,VkImage,int*fd){
  if(fd)*fd=-1;
  queueLock.lock();
  auto* entry=releaseQueues;
  while(entry&&entry->queue!=q)entry=entry->next;
  queueLock.unlock();
  if(!entry)return VK_ERROR_INITIALIZATION_FAILED;
  // Vulkan externally synchronizes access to this queue. Other queues can
  // submit independently while this queue is submitting and exporting.
  const VkDevice d=entry->device;
  auto submit=entry->submit;
  auto create=entry->create;
  auto exportFd=entry->exportFd;
  if(!submit||(fd&&(!create||!exportFd)))return VK_ERROR_EXTENSION_NOT_PRESENT;
  if(fd&&entry->exportError)return entry->exportError;
  VkPipelineStageFlags localStages[16];
  auto* stages=n<=16?localStages:(VkPipelineStageFlags*)calloc(n,sizeof(VkPipelineStageFlags));
  if(!stages)return VK_ERROR_OUT_OF_HOST_MEMORY;
  for(u32 i=0;i<n;i++)stages[i]=VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
  VkResult result=VK_SUCCESS;
  VkSemaphore& signal=entry->ring[entry->at&31];
  if(fd&&!signal){
    VkExportSemaphoreCreateInfo e{VK_STRUCTURE_TYPE_EXPORT_SEMAPHORE_CREATE_INFO,nullptr,VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_SYNC_FD_BIT};
    VkSemaphoreCreateInfo c{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO,&e,0};
    result=create(d,&c,nullptr,&signal);
  }
  if(!result){
    VkSubmitInfo info{VK_STRUCTURE_TYPE_SUBMIT_INFO,nullptr,n,w,stages,0,nullptr,fd?1u:0u,fd?&signal:nullptr};
    result=submit(q,1,&info,VK_NULL_HANDLE);
  }
  if(!result&&fd){
    VkSemaphoreGetFdInfoKHR g{VK_STRUCTURE_TYPE_SEMAPHORE_GET_FD_INFO_KHR,nullptr,signal,VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_SYNC_FD_BIT};
    result=exportFd(d,&g,fd);
    // A failed export leaves ownership of the pending signal with Vulkan.
    if(result)entry->exportError=result;
    else ++entry->at;
  }
  if(stages!=localStages)free(stages);
  return result;
}
API VkResult x_vkSetFrontWindowStatusHUAWEI(VkDevice,void*){ return VK_SUCCESS; }
// ---- instance and device ----
API VkResult x_vkCreateInstance(const VkInstanceCreateInfo*c,const VkAllocationCallbacks*a,VkInstance*o){ if(!load())return VK_ERROR_INCOMPATIBLE_DRIVER; VkResult r=((PFN_vkCreateInstance)tu_gipa(nullptr,"vkCreateInstance"))(c,a,o); if(!r)inst=*o; else LOG(6,"instance: %{public}d",r); return r; }
static const VkExtensionProperties own[]={{"VK_OHOS_native_buffer",11},{"VK_OHOS_external_memory",1}};
static const char*const need[]={"VK_KHR_external_memory_fd","VK_EXT_external_memory_dma_buf","VK_EXT_image_drm_format_modifier","VK_KHR_external_semaphore_fd","VK_KHR_external_fence_fd","VK_KHR_push_descriptor"};
API VkResult x_vkEnumerateDeviceExtensionProperties(VkPhysicalDevice p,const char*layer,u32*n,VkExtensionProperties*o){ auto f=I(vkEnumerateDeviceExtensionProperties); u32 k=0; VkResult r=f(p,layer,&k,nullptr); if(r)return r; VkExtensionProperties*t=(VkExtensionProperties*)calloc(k+2,sizeof(VkExtensionProperties)); f(p,layer,&k,t); memcpy(t+k,own,sizeof own); k+=2; if(!o)*n=k; else { u32 c=*n<k?*n:k; memcpy(o,t,c*sizeof *t); *n=c; r=c<k?VK_INCOMPLETE:VK_SUCCESS; } free(t); return r; }
API VkResult x_vkCreateDevice(VkPhysicalDevice p,const VkDeviceCreateInfo*c,const VkAllocationCallbacks*a,VkDevice*o){ VkDeviceCreateInfo k=*c; const char**e=(const char**)calloc(k.enabledExtensionCount+16,sizeof(char*)); u32 n=0; for(u32 i=0;i<c->enabledExtensionCount;i++)if(!strstr(c->ppEnabledExtensionNames[i],"_OHOS_")&&!strstr(c->ppEnabledExtensionNames[i],"_HUAWEI_"))e[n++]=c->ppEnabledExtensionNames[i]; for(auto*s:need){ bool have=false; for(u32 i=0;i<n;i++)have|=!strcmp(e[i],s); if(!have)e[n++]=s; } VkPhysicalDeviceRasterizationOrderAttachmentAccessFeaturesEXT ro{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RASTERIZATION_ORDER_ATTACHMENT_ACCESS_FEATURES_EXT};
  if(gpu_backend()==msh_gpu::Backend::Android){
    const char *ext=VK_EXT_RASTERIZATION_ORDER_ATTACHMENT_ACCESS_EXTENSION_NAME;
    auto enumExt=I(vkEnumerateDeviceExtensionProperties);
    u32 count=0; bool supported=false;
    if(!enumExt(p,nullptr,&count,nullptr)&&count&&count<=4096){
      auto*props=(VkExtensionProperties*)calloc(count,sizeof(VkExtensionProperties));
      if(props){ if(!enumExt(p,nullptr,&count,props))for(u32 i=0;i<count;i++)supported|=!strcmp(props[i].extensionName,ext); free(props); }
    }
    if(supported){
      VkPhysicalDeviceRasterizationOrderAttachmentAccessFeaturesEXT features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RASTERIZATION_ORDER_ATTACHMENT_ACCESS_FEATURES_EXT};
      VkPhysicalDeviceFeatures2 f{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,&features};
      I(vkGetPhysicalDeviceFeatures2)(p,&f);
      if(features.rasterizationOrderColorAttachmentAccess){
        bool have=false;
        for(u32 i=0;i<n;i++)have|=!strcmp(e[i],ext);
        if(!have)e[n++]=ext;
        if(!find(k.pNext,ro.sType)){
          ro.pNext=(void*)k.pNext;ro.rasterizationOrderColorAttachmentAccess=VK_TRUE;k.pNext=&ro;
        }
      }
    }
    // Never invent ROAA support. Explicit unsupported guest requests are left
    // intact so that the Android driver can reject them.
  }
  bool roOn=false; for(u32 t=0;t<n;t++)roOn|=!strcmp(e[t],VK_EXT_RASTERIZATION_ORDER_ATTACHMENT_ACCESS_EXTENSION_NAME)||!strcmp(e[t],"VK_ARM_rasterization_order_attachment_access");
  auto*rf=(const VkPhysicalDeviceRasterizationOrderAttachmentAccessFeaturesEXT*)find(k.pNext,ro.sType);
  roOn=roOn&&rf&&rf->rasterizationOrderColorAttachmentAccess;
  k.enabledExtensionCount=n; k.ppEnabledExtensionNames=e; tu_gdpa=I(vkGetDeviceProcAddr); VkResult r=I(vkCreateDevice)(p,&k,a,o); if(!r){ if(!dev0)dev0=*o; if(roOn)roRemember(*o); if(gpu_backend()==msh_gpu::Backend::Android)LOG(4,"ROAA enabled: %{public}d",roOn); } else { LOG(6,"device: %{public}d",r); for(u32 i=0;i<n;i++)LOG(5,"asked for %{public}s",e[i]); } free(e); return r; }
API void x_vkDestroyDevice(VkDevice d,const VkAllocationCallbacks*a){ roForget(d); releaseDeviceQueues(d); auto f=(PFN_vkDestroyDevice)tu_gdpa(d,"vkDestroyDevice"); f(d,a); }
#include "blur.h"
// ---- entry points ----
// A shader that reads the pixel it draws over (an input attachment that is also the target): DDGR counts the edges of its paths that way, triangle over triangle.
// Huawei's GPU keeps their order by itself, others only where the pipeline asks for it; without it icons and other paths vanish.
static VkShaderModule fetchers[256]; static struct Cnt{ int v; void operator++(int){ __atomic_add_fetch(&v,1,__ATOMIC_ACQ_REL); } void operator--(int){ __atomic_sub_fetch(&v,1,__ATOMIC_ACQ_REL); } operator int(){ return __atomic_load_n(&v,__ATOMIC_ACQUIRE); } } nfetch;
API VkResult x_vkCreateShaderModule(VkDevice d,const VkShaderModuleCreateInfo*c,const VkAllocationCallbacks*a,VkShaderModule*o){ VkResult r=D(vkCreateShaderModule)(d,c,a,o); if(!r)for(size_t i=5;i+1<c->codeSize/4&&c->pCode[i]==0x20011;i+=2)if(c->pCode[i+1]==40){ for(auto&f:fetchers){ VkShaderModule z=VK_NULL_HANDLE; if(__atomic_compare_exchange_n(&f,&z,*o,false,__ATOMIC_ACQ_REL,__ATOMIC_RELAXED)){ nfetch++; break; } } break; } return r; }
API void x_vkDestroyShaderModule(VkDevice d,VkShaderModule m,const VkAllocationCallbacks*a){ if(m&&nfetch)for(auto&f:fetchers)if(__atomic_load_n(&f,__ATOMIC_ACQUIRE)==m){ __atomic_store_n(&f,(VkShaderModule)VK_NULL_HANDLE,__ATOMIC_RELEASE); nfetch--; } D(vkDestroyShaderModule)(d,m,a); }
API VkResult x_vkCreateGraphicsPipelines(VkDevice d,VkPipelineCache pc,u32 n,const VkGraphicsPipelineCreateInfo*ci,const VkAllocationCallbacks*a,VkPipeline*o){ if(!nfetch||n>16||(gpu_backend()==msh_gpu::Backend::Android&&!roEnabled(d)))return D(vkCreateGraphicsPipelines)(d,pc,n,ci,a,o); VkGraphicsPipelineCreateInfo k[16]; VkPipelineColorBlendStateCreateInfo b[16]; for(u32 i=0;i<n;i++){ k[i]=ci[i]; bool reads=false; for(u32 j=0;j<k[i].stageCount;j++)if(k[i].pStages[j].stage==VK_SHADER_STAGE_FRAGMENT_BIT&&k[i].pStages[j].module)for(auto&f:fetchers)reads|=__atomic_load_n(&f,__ATOMIC_ACQUIRE)==k[i].pStages[j].module; if(reads&&k[i].pColorBlendState){ b[i]=*k[i].pColorBlendState; b[i].flags|=VK_PIPELINE_COLOR_BLEND_STATE_CREATE_RASTERIZATION_ORDER_ATTACHMENT_ACCESS_BIT_EXT; k[i].pColorBlendState=&b[i]; } } return D(vkCreateGraphicsPipelines)(d,pc,n,k,a,o); }

// Smaller and smaller copies of a picture (its mip levels): DDGR halves the sides until both are 0, although a side is never less than 1. For a picture of 150 x 1250 the ninth level is asked for as 0 x 4.
// Turnip takes the last column to be 0-1, the GPU writes 16384 pixels a row far behind the picture and hangs, and with it HarmonyOS' whole screen (the clock's list did it). A side of 0 becomes 1; what cannot be put right is left out.
static bool thick(VkOffset3D*o){ if(o[0].x==o[1].x){ if(o[0].x)return false; o[1].x=1; } if(o[0].y==o[1].y){ if(o[0].y)return false; o[1].y=1; } return true; }
template<class R> static bool thin(const R*r,u32 n){ auto none=[](const VkOffset3D*o){ return o[0].x==o[1].x||o[0].y==o[1].y; }; for(u32 i=0;i<n;i++)if(none(r[i].srcOffsets)||none(r[i].dstOffsets))return true; return false; }
API void x_vkCmdBlitImage(VkCommandBuffer c,VkImage s,VkImageLayout sl,VkImage t,VkImageLayout tl,u32 n,const VkImageBlit*r,VkFilter f){ if(!thin(r,n)){ D(vkCmdBlitImage)(c,s,sl,t,tl,n,r,f); return; } for(u32 i=0;i<n;i++){ VkImageBlit k=r[i]; if(thick(k.srcOffsets)&&thick(k.dstOffsets))D(vkCmdBlitImage)(c,s,sl,t,tl,1,&k,f); } }
API void x_vkCmdBlitImage2(VkCommandBuffer c,const VkBlitImageInfo2*b){ auto go=D(vkCmdBlitImage2); if(!go)go=D(vkCmdBlitImage2KHR); if(!thin(b->pRegions,b->regionCount)){ go(c,b); return; } for(u32 i=0;i<b->regionCount;i++){ VkImageBlit2 k=b->pRegions[i]; VkBlitImageInfo2 o=*b; o.regionCount=1; o.pRegions=&k; if(thick(k.srcOffsets)&&thick(k.dstOffsets))go(c,&o); } }

struct Ent { const char*n; PFN_vkVoidFunction f; };
#define E(n) {#n,(PFN_vkVoidFunction)x_##n}
static VKAPI_ATTR PFN_vkVoidFunction x_vkGetInstanceProcAddr(VkInstance,const char*n); static VKAPI_ATTR PFN_vkVoidFunction x_vkGetDeviceProcAddr(VkDevice,const char*n);
// 0 for the renderer, because with a tile size it leaves out everything between several changed places and counts on an addition of Huawei's to keep it.
// When the clock and the text cursor changed together, the box around both lost its icons, texts and windows.
API void x_vkGetRenderAreaGranularity(VkDevice d,VkRenderPass p,VkExtent2D*g){ static int rs=-1; if(rs<0){ char b[256]; int f=open("/proc/self/cmdline",O_RDONLY|O_CLOEXEC),n=f<0?0:(int)read(f,b,255); if(f>=0)close(f); b[n>0?n:0]=0; rs=strstr(b,"render_service")!=nullptr; } if(rs&&(gpu_backend()!=msh_gpu::Backend::Android||roEnabled(d)))*g={0,0}; else D(vkGetRenderAreaGranularity)(d,p,g); }
static const Ent mine[]={E(vkGetInstanceProcAddr),E(vkGetRenderAreaGranularity),E(vkGetDeviceProcAddr),E(vkCreateInstance),E(vkCreateDevice),E(vkDestroyDevice),E(vkGetDeviceQueue),E(vkGetDeviceQueue2),E(vkEnumerateDeviceExtensionProperties),E(vkGetPhysicalDeviceImageFormatProperties2),{"vkGetPhysicalDeviceImageFormatProperties2KHR",(PFN_vkVoidFunction)x_vkGetPhysicalDeviceImageFormatProperties2},E(vkAllocateMemory),E(vkCreateImage),E(vkDestroyImage),E(vkBindImageMemory2),{"vkBindImageMemory2KHR",(PFN_vkVoidFunction)x_vkBindImageMemory2},E(vkCreateImageView),E(vkCreateSamplerYcbcrConversion),{"vkCreateSamplerYcbcrConversionKHR",(PFN_vkVoidFunction)x_vkCreateSamplerYcbcrConversion},
 E(vkQueryHpsEffectTypeHUAWEI),E(vkGetBlurImageSizeHUAWEI),E(vkCmdDrawImageEffectHUAWEI),E(vkCmdBeginRenderPass),E(vkCmdBeginRenderPass2),{"vkCmdBeginRenderPass2KHR",(PFN_vkVoidFunction)x_vkCmdBeginRenderPass2},E(vkBeginCommandBuffer),E(vkEndCommandBuffer),E(vkCmdPushConstants),E(vkCreateRenderPass),E(vkCreateRenderPass2),{"vkCreateRenderPass2KHR",(PFN_vkVoidFunction)x_vkCreateRenderPass2},E(vkDestroyRenderPass),E(vkCmdBindPipeline),E(vkCmdSetViewport),E(vkCmdSetScissor),E(vkCreateShaderModule),E(vkDestroyShaderModule),E(vkCreateGraphicsPipelines),E(vkCmdBlitImage),E(vkCmdBlitImage2),{"vkCmdBlitImage2KHR",(PFN_vkVoidFunction)x_vkCmdBlitImage2},E(vkGetNativeBufferPropertiesOHOS),E(vkGetMemoryNativeBufferOHOS),E(vkGetSwapchainGrallocUsageOHOS),E(vkAcquireImageOHOS),E(vkQueueSignalReleaseImageOHOS),E(vkSetFrontWindowStatusHUAWEI)};
static PFN_vkVoidFunction look(const char*n){ for(auto&e:mine)if(!strcmp(e.n,n))return e.f; return nullptr; }
static VKAPI_ATTR PFN_vkVoidFunction x_vkGetInstanceProcAddr(VkInstance i,const char*n){ if(!n||!load())return nullptr; if(auto f=look(n))return f; return tu_gipa(i,n); }
static VKAPI_ATTR PFN_vkVoidFunction x_vkGetDeviceProcAddr(VkDevice d,const char*n){ if(!n)return nullptr; if((!strcmp(n,"vkGetDeviceQueue2")||!strcmp(n,"vkGetDeviceQueue"))&&(!tu_gdpa||!tu_gdpa(d,n)))return nullptr; if(auto f=look(n))return f; if(!tu_gdpa)tu_gdpa=I(vkGetDeviceProcAddr); return tu_gdpa(d,n); }
EXPORT PFN_vkVoidFunction vk_icdGetInstanceProcAddr(VkInstance i,const char*n){ return x_vkGetInstanceProcAddr(i,n); }
EXPORT PFN_vkVoidFunction vk_icdGetPhysicalDeviceProcAddr(VkInstance i,const char*n){ if(!load())return nullptr; if(!strncmp(n,"vkGetPhysicalDevice",19)||!strcmp(n,"vkEnumerateDeviceExtensionProperties")||!strcmp(n,"vkCreateDevice"))if(auto f=look(n))return f; return tu_gpdpa?tu_gpdpa(i,n):nullptr; }
EXPORT VkResult vk_icdNegotiateLoaderICDInterfaceVersion(u32*v){ if(*v>5)*v=5; return VK_SUCCESS; }
