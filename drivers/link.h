// Buffers come from the Android app (those that can be shown) or from the kernel's dma-buf heap;
// On Adreno, fences are KGSL sync files. Both Pixel backends waits for D_DONE.
#pragma once
#include "disp.h"
#include "disp_packet.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sched.h>
#include <time.h>
#include <unistd.h>
#include <dlfcn.h>
#include "gpu_backend.h"
#include "yuv_layout.h"
static msh_gpu::Backend gpu_backend(){
  using namespace msh_gpu;
  const char*mode=getenv("MSH_PIXEL_GPU");
  bool android=mode?!strcmp(mode,"android"):!access("/vendor/etc/msh_pixel_vulkan",F_OK);
  return select(access("/dev/kgsl-3d0", F_OK)==0,
                access(library(Backend::Lavapipe), R_OK)==0,
                android && access(library(Backend::Android),R_OK)==0);
}
#ifdef SYSTEM_NEW
void*operator new(size_t n); void operator delete(void*p)noexcept;
#else
void*operator new(size_t n){ return calloc(1,n); } void operator delete(void*p)noexcept{ free(p); } void operator delete(void*p,size_t)noexcept{ free(p); }
#endif
#define EXPORT extern "C" __attribute__((visibility("default")))
struct Lock { u32 v=0; void lock(){ for(int i=0;__atomic_exchange_n(&v,1,__ATOMIC_ACQUIRE);i++)if(i>200)sched_yield(); } void unlock(){ __atomic_store_n(&v,0,__ATOMIC_RELEASE); } };
struct NB { u32 id; u64 off,size; u32 w,h,stride,fmt; u64 usage; }; // off: the inode, which names a dma-buf in every process
struct PL { NB nb; int dst[4],crop[4]; u32 alpha,blend,flags,color; };
struct BufferHandle { int fd,width,stride,height,size,format; u64 usage; void*virAddr; u64 phyAddr; u32 reserveFds,reserveInts; int reserve[]; };
// YUV metadata extends the existing MSH1 handle with offset and layout mode.
static u64 yuv_offset(const BufferHandle&h){
  if(h.reserveFds==1&&h.reserveInts==3&&h.reserve[1]==0x4d534831){
    msh_yuv::Layout a{(u32)h.stride,(u32)h.reserve[3],(u32)h.reserve[2],(u32)h.size};
    if(msh_yuv::valid(a,(u32)h.width,(u32)h.height,(u32)h.format))return a.uv;
  }
  return msh_yuv::legacyOffset((u32)h.stride,(u32)h.height);
}
static u32 yuv_mode(const BufferHandle&h){
  if(h.reserveFds==1&&h.reserveInts==3&&h.reserve[1]==0x4d534831){
    msh_yuv::Layout a{(u32)h.stride,(u32)h.reserve[3],(u32)h.reserve[2],(u32)h.size};
    if(msh_yuv::valid(a,(u32)h.width,(u32)h.height,(u32)h.format))return a.mode;
  }
  return 0;
}
struct Ctx { int s=-1,kgsl=-1; u32 tl=0; u64 submits=0,done=0; }; static Ctx X; static Lock Xl;
static u64 now(){ timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return t.tv_sec*1000000000ull+t.tv_nsec; }
static bool d_send(int s,const DMsg&m,size_t n,const int*fds,int nf){
  if(nf<0||nf>D_MAXL+1)return false;
  ssize_t r;
  if(!nf){do r=send(s,&m,n,MSG_NOSIGNAL);while(r<0&&errno==EINTR);}
  else{
    iovec v={(void*)&m,n}; alignas(8) char c[CMSG_SPACE(4*(D_MAXL+1))]={}; msghdr h{};
    h.msg_iov=&v; h.msg_iovlen=1; h.msg_control=c; h.msg_controllen=CMSG_SPACE(4*nf);
    cmsghdr*q=CMSG_FIRSTHDR(&h); q->cmsg_level=SOL_SOCKET; q->cmsg_type=SCM_RIGHTS; q->cmsg_len=CMSG_LEN(4*nf); memcpy(CMSG_DATA(q),fds,4*nf);
    do r=sendmsg(s,&h,MSG_NOSIGNAL);while(r<0&&errno==EINTR);
  }
  return r==(ssize_t)n;
}
static bool d_recv(int s,DMsg&m,int*fd){
  iovec v={&m,sizeof m}; alignas(8) char c[CMSG_SPACE(16)]; msghdr h; ssize_t r;
  do{h={};h.msg_iov=&v;h.msg_iovlen=1;h.msg_control=c;h.msg_controllen=sizeof c;r=recvmsg(s,&h,MSG_CMSG_CLOEXEC);}while(r<0&&errno==EINTR);
  if(fd)*fd=-1;
  if(r<=0)return false;
  int files[4]; int n=msh_disp::takeFds(c,h.msg_controllen<=sizeof c?h.msg_controllen:sizeof c,files,4,[](int f){close(f);});
  if(n<0)return false;
  bool ok=!(h.msg_flags&(MSG_TRUNC|MSG_CTRUNC))&&msh_disp::validRecord(m,(size_t)r)&&(!fd||n<=1);
  if(ok&&fd&&n){*fd=files[0];return true;}
  while(n)close(files[--n]);
  return ok;
}
static int d_connect(){ int s=socket(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0); if(s<0)return -1; sockaddr_un a; memset(&a,0,sizeof a); a.sun_family=AF_UNIX; strcpy(a.sun_path,MSHDISP); if(connect(s,(sockaddr*)&a,offsetof(sockaddr_un,sun_path)+strlen(MSHDISP)+1)){ close(s); return -1; } return s; }
// Separate request socket: never race buffer allocation replies on X.s.
static bool pvr_yuv_layout(u32 w,u32 h,u32 fmt,msh_yuv::Layout&out){
  if(!msh_yuv::format(fmt)||!w||!h||w>8192||h>8192)return false;
  if(gpu_backend()!=msh_gpu::Backend::Android||access("/vendor/etc/msh_powervr",F_OK))return false;
  // Per-process cache avoids a socket connection, thread and IPC on every
  // allocation of a video frame. Both chroma orders have the same layout.
  fmt=msh_yuv::pixelBytes(fmt)==1?24:35;
  struct Cached { u32 w,h,fmt; bool known,ok; msh_yuv::Layout value; };
  static Cached cache[64]; static u32 next; static Lock lock;
  lock.lock();
  for(const auto& c:cache)if(c.known&&c.w==w&&c.h==h&&c.fmt==fmt){
    bool ok=c.ok;out=c.value;lock.unlock();return ok;
  }
  lock.unlock();
  int s=d_connect(); if(s<0)return false;
  timeval tv={5,0}; setsockopt(s,SOL_SOCKET,SO_RCVTIMEO,&tv,sizeof tv);setsockopt(s,SOL_SOCKET,SO_SNDTIMEO,&tv,sizeof tv);
  DMsg m{};m.type=D_YUV_LAYOUT;m.w=w;m.h=h;m.fmt=fmt;
  bool ok=d_send(s,m,D_HEAD,nullptr,0)&&d_recv(s,m,nullptr)&&m.type==D_YUV_LAYOUT&&m.w==(int)w&&m.h==(int)h&&m.fmt==fmt;
  close(s); if(!ok)return false;
  out={m.stride,m.n,m.seq,m.size}; bool valid=msh_yuv::valid(out,w,h,fmt);
  // Cache explicit negative replies too, but never timeouts or failed IPC.
  if(valid||(!m.n&&!m.stride&&!m.seq&&!m.size)){
    lock.lock();cache[next++%64]={w,h,fmt,true,valid,out};lock.unlock();
  }
  return valid;
}
static bool up(){ if(X.s>=0)return true; Xl.lock(); if(X.s<0)X.s=d_connect(); Xl.unlock(); return X.s>=0; }
static bool nb_from(const BufferHandle*h,NB*n){ struct stat st; if(!h||h->fd<0||fstat(h->fd,&st))return false; *n=NB{1,(u64)st.st_ino,(u64)h->size,(u32)h->width,(u32)h->height,(u32)h->stride,(u32)h->format,h->usage}; return true; }
// ---- fences ----
struct KtCreate { u64 seqno; u32 id,pad; }; struct KtVal { u64 seqno; u32 tl,pad; }; struct KtSignal { u64 p; u32 count,size; }; struct KtGet { u64 seqno; u32 tl; int fd; };
static bool fences(){ if(X.tl)return true; Xl.lock(); if(!X.tl){ if(X.kgsl<0)X.kgsl=open("/dev/kgsl-3d0",O_RDWR|O_CLOEXEC); KtCreate c={0,0,0}; if(X.kgsl>=0&&!ioctl(X.kgsl,_IOWR(9,0x58,KtCreate),&c))X.tl=c.id; } Xl.unlock(); return X.tl; }
static int seq_fd(u64 seq){ if(__atomic_load_n(&X.done,__ATOMIC_ACQUIRE)>=seq||!fences())return -1; KtGet g={seq,X.tl,-1}; if(ioctl(X.kgsl,_IOWR(9,0x5C,KtGet),&g))return -1; return g.fd; }
static void seq_done(u64 seq){ Xl.lock(); bool on=seq>X.done; if(on)__atomic_store_n(&X.done,seq,__ATOMIC_RELEASE); Xl.unlock(); if(on&&X.tl){ KtVal v={seq,X.tl,0}; KtSignal s={(u64)&v,1,sizeof v}; ioctl(X.kgsl,_IOW(9,0x5B,KtSignal),&s); } }
// ---- buffers ----
struct HeapAlloc { u64 len; u32 fd,fd_flags; u64 heap_flags; };
static int heap_alloc(u64 n){ static int h=-1; if(h<0)h=open("/dev/dma_heap/system",O_RDONLY|O_CLOEXEC); HeapAlloc a={(n+4095)&~4095ull,0,O_RDWR|O_CLOEXEC,0}; if(h<0||ioctl(h,_IOWR('H',0,HeapAlloc),&a))return -1; return (int)a.fd; }
static int ask_alloc(DMsg&m){ if(!up())return -1; int fd=-1; static Lock l; l.lock(); bool ok=d_send(X.s,m,D_HEAD,nullptr,0)&&d_recv(X.s,m,&fd)&&fd>=0; l.unlock(); return ok?fd:-1; }
static int plain_alloc(u64 n){ int fd=heap_alloc(n); if(fd>=0)return fd; DMsg m; memset(&m,0,D_HEAD); m.type=D_PLAIN; m.size=(n+4095)&~4095ull; return ask_alloc(m); }
static int screen_alloc(u32 w,u32 h,u32 fmt,u64 usage,u32 stride,u64 size){ if(!d_screen(fmt,usage))return -1; DMsg m; memset(&m,0,D_HEAD); m.type=D_ALLOC; m.seq=msh_gpu::strictPresentation(gpu_backend())?1:0; m.w=(int)w; m.h=(int)h; m.fmt=fmt; m.usage=usage; m.stride=stride; m.size=size; return ask_alloc(m); }
static void screen_free(int fd,u32 fmt,u64 usage){ struct stat st; if(X.s<0||!d_screen(fmt,usage)||fstat(fd,&st))return; DMsg m; memset(&m,0,D_HEAD); m.type=D_FREE; m.seq=(u64)st.st_ino; d_send(X.s,m,D_HEAD,nullptr,0); }
struct BufSync { u64 flags; }; static void cpu_sync(int fd,bool end){ BufSync s={3ull|(end?4:0)}; ioctl(fd,_IOW('b',0,BufSync),&s); }
