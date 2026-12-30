// The Android side of the display: gives HarmonyOS memory that Android's compositor can show, and hands the finished pictures to it (SurfaceControl), so nothing
// is copied between render_service and the screen. Built without the NDK: the few functions of the public libraries are declared here.
#include "disp.h"
#include "disp_packet.h"
#include "vib.h"
#include "vib_wire.h"
#include "pcm_ring.h"
#include "cadence.h"
#define J extern "C" __attribute__((visibility("default")))
extern "C" {
void*dlopen(const char*,int); void*dlsym(void*,const char*);
typedef __SIZE_TYPE__ size_t; typedef long ssize_t; struct iovec{ void*b; size_t n; }; struct msghdr{ void*name; u32 namelen; iovec*iov; size_t iovlen; void*control; size_t controllen; int flags; }; struct pollfd{ int fd; short ev,rev; };
int socket(int,int,int); int bind(int,const void*,u32); int listen(int,int); int shutdown(int,int); int accept4(int,void*,u32*,int); ssize_t send(int,const void*,size_t,int); ssize_t sendmsg(int,const msghdr*,int); ssize_t recvmsg(int,msghdr*,int); int poll(pollfd*,unsigned long,int); int close(int); int dup(int); int fstat(int,void*); int getsockopt(int,int,int,void*,u32*); u32 getuid(); int usleep(u32); int fcntl(int,int,...); int memfd_create(const char*,unsigned); int ftruncate(int,long); void*mmap(void*,size_t,int,int,int,long); int munmap(void*,size_t); long syscall(long,...); struct timespec{ long s,n; }; int clock_gettime(int,timespec*);
void*memset(void*,int,size_t); void*memcpy(void*,const void*,size_t); size_t strlen(const char*); int*__errno(); int pthread_create(long*,const void*,void*(*)(void*),void*); int pthread_detach(long); int __android_log_print(int,const char*,const char*,...);
struct ARect{ int l,t,r,b; }; struct AHB; struct AHBDesc{ u32 w,h,layers,format; u64 usage; u32 stride,r0; u64 r1; }; struct NH{ int version,numFds,numInts,data[]; };
int AHardwareBuffer_allocate(const AHBDesc*,AHB**); void AHardwareBuffer_describe(const AHB*,AHBDesc*); void AHardwareBuffer_release(AHB*); const NH*AHardwareBuffer_getNativeHandle(const AHB*);
struct Win; struct SC; struct Tx; struct Stats; Win*ANativeWindow_fromSurface(void*env,void*surface); void ANativeWindow_release(Win*);
void ASurfaceTransaction_setScale(Tx*,SC*,float,float);
void ASurfaceTransaction_setEnableBackPressure(Tx*,SC*,bool);
SC*ASurfaceControl_createFromWindow(Win*,const char*); SC*ASurfaceControl_create(SC*,const char*); void ASurfaceControl_acquire(SC*); void ASurfaceControl_release(SC*); Tx*ASurfaceTransaction_create(); void ASurfaceTransaction_delete(Tx*); void ASurfaceTransaction_apply(Tx*);
void ASurfaceTransaction_setBuffer(Tx*,SC*,AHB*,int fence); void ASurfaceTransaction_setVisibility(Tx*,SC*,signed char); void ASurfaceTransaction_setDesiredPresentTime(Tx*,long); void ASurfaceTransaction_setZOrder(Tx*,SC*,int); void ASurfaceTransaction_setGeometry(Tx*,SC*,const ARect&src,const ARect&dst,int tr); void ASurfaceTransaction_setBufferAlpha(Tx*,SC*,float); void ASurfaceTransaction_setBufferTransparency(Tx*,SC*,signed char); void ASurfaceTransaction_setColor(Tx*,SC*,float,float,float,float,int); void ASurfaceTransaction_setOnComplete(Tx*,void*,void(*)(void*,Stats*)); void ASurfaceTransaction_setFrameRate(Tx*,SC*,float,signed char); void ASurfaceTransaction_reparent(Tx*,SC*,SC*);
int AHardwareBuffer_lock(AHB*,u64 usage,int fence,const ARect*,void**); int AHardwareBuffer_unlock(AHB*,int*fence);
i64_ ASurfaceTransactionStats_getLatchTime(Stats*);
int ASurfaceTransactionStats_getPreviousReleaseFenceFd(Stats*,SC*); struct AA; struct AAB; int AAudio_createStreamBuilder(AAB**); void AAudioStreamBuilder_setFormat(AAB*,int); void AAudioStreamBuilder_setSampleRate(AAB*,int); void AAudioStreamBuilder_setChannelCount(AAB*,int); void AAudioStreamBuilder_setDirection(AAB*,int); void AAudioStreamBuilder_setInputPreset(AAB*,int); void AAudioStreamBuilder_setDataCallback(AAB*,int(*)(AA*,void*,void*,int),void*); void AAudioStreamBuilder_setErrorCallback(AAB*,void(*)(AA*,void*,int),void*); int AAudioStreamBuilder_openStream(AAB*,AA**); int AAudioStreamBuilder_delete(AAB*); void AAudioStreamBuilder_setPerformanceMode(AAB*,int);
int AAudioStream_requestStart(AA*); int AAudioStream_close(AA*); int AAudioStream_getBufferSizeInFrames(AA*); int AAudioStream_setBufferSizeInFrames(AA*,int); int AAudioStream_getFramesPerBurst(AA*); int AAudioStream_getXRunCount(AA*); int AAudioStream_getPerformanceMode(AA*); long AAudioStream_getFramesWritten(AA*); int AAudioStream_getTimestamp(AA*,int,long*,long*); const char*AAudio_convertResultToText(int); int AAudioStream_getChannelCount(AA*); int AAudioStream_getSampleRate(AA*); int AAudioStream_getFormat(AA*);
void AChoreographer_registerRefreshRateCallback(void*,void(*)(i64_,void*),void*);
void*AChoreographer_getInstance(); void AChoreographer_postFrameCallback64(void*,void(*)(u64,void*),void*); void*ALooper_prepare(int); int ALooper_pollOnce(int,int*,int*,void**); void ALooper_wake(void*); }
#define LOG(...) __android_log_print(4,"msh",__VA_ARGS__)
#include "display_lock.h"
#include "wait_word.h"
#include "vib_queue.h"
#include "listener_slot.h"
struct ScreenFutex {
  // ARM64 Linux futex syscall and the private wait/wake operations.
  static constexpr long number=98;
  static constexpr int waitPrivate=128,wakePrivate=129;
  template<class T> static void wait(T* state,unsigned value){ syscall(number,state,waitPrivate,value,nullptr); }
  template<class T> static void wakeAll(T* state){ syscall(number,state,wakePrivate,0x7fffffff); }
  static void wake(unsigned* state){ syscall(number,state,wakePrivate,1); }
};
using Lk=DisplayLock<ScreenFutex>;
struct Buf{ u64 ino; AHB*b; u32 w,h; int pins; bool dead; Buf*next; }; static Buf*bufs[256]; static Lk bl; static u32 nbuf;
static Buf*buf_get(u64 ino,int pin){ bl.lock(); Buf*b=bufs[ino&255]; while(b&&b->ino!=ino)b=b->next; if(b)b->pins+=pin; bl.unlock(); return b; }
static void buf_drop(u64 ino,int pin,bool dead){ bl.lock(); for(Buf**p=&bufs[ino&255];*p;p=&(*p)->next)if((*p)->ino==ino){ Buf*b=*p; b->pins-=pin; b->dead|=dead; if(b->dead&&b->pins<=0){ *p=b->next; nbuf--; bl.unlock(); AHardwareBuffer_release(b->b); delete b; return; } break; } bl.unlock(); }
void*operator new(size_t n){ extern void*malloc_(size_t)__asm__("malloc"); void*p=malloc_(n); memset(p,0,n); return p; } void operator delete(void*p)noexcept{ extern void free_(void*)__asm__("free"); free_(p); } void operator delete(void*p,size_t)noexcept{ operator delete(p); }
static bool put(int s,const DMsg&m,size_t n,int fd,int how=0x4000){
  ssize_t r;
  if(fd<0){ do r=send(s,&m,n,how); while(r<0&&*__errno()==4); }
  else{
    iovec v={(void*)&m,n};
    struct{ u64 len; int level,type; int fd,pad; }c={20,1,1,fd,0};
    msghdr h{}; h.iov=&v; h.iovlen=1; h.control=&c; h.controllen=sizeof c;
    do r=sendmsg(s,&h,how); while(r<0&&*__errno()==4);
  }
  return r==(ssize_t)n;
}
static int get(int s,DMsg&m,int*fds,int cap){
  iovec v={&m,sizeof m}; alignas(8) u8 c[128]; msghdr h; ssize_t r;
  do{ h={}; h.iov=&v; h.iovlen=1; h.control=c; h.controllen=sizeof c; r=recvmsg(s,&h,0x40000000); }while(r<0&&*__errno()==4);
  if(r<=0)return -1;
  int n=msh_disp::takeFds(c,h.controllen<=sizeof c?h.controllen:sizeof c,fds,(unsigned)cap,[](int fd){close(fd);});
  if(n<0)return -1;
  if((h.flags&0x28)||!msh_disp::validRecord(m,(size_t)r)){while(n)close(fds[--n]);return -1;}
  return n;
}
// ---- the screen ----
static SC*root,*sc[D_MAXL]; static u64 onsc[D_MAXL]; static bool shown[D_MAXL]; static Lk sl; static int W,H,HZ=120,DPI=400; static int comp=-1; static u64 display_epoch,frames; static bool visible; static Lk cl;
// Published and read under sl. Choreographer calls stay on its owner thread.
static void*beat_looper;
static void tell(u32 type,u64 seq,u64 epoch=0,u32 hz=0){ cl.lock(); if(comp>=0&&(type==D_VSYNC||epoch==display_epoch)){ DMsg m; memset(&m,0,D_HEAD); m.type=type; m.seq=seq; m.hz=(int)hz; put(comp,m,D_HEAD,-1,type==D_VSYNC?0x4040:0x4000); } cl.unlock(); } // a beat that finds no room is dropped, nothing may wait behind it
// What the panel shows (its layers with their buffers) can be held, to make a small picture of it: when HarmonyOS' screen is left, sent to sleep or switched off. Nothing of it runs for each picture but the copy of the list.
// Android 14 on: a picture whose white is brighter than an ordinary white
static void(*bright)(Tx*,SC*,float,float); static void(*space)(Tx*,SC*,int); static float over[D_MAXL];
static void light(Tx*t,SC*s,u32 i,float o){ if(o<1)o=1; if(o==over[i])return; static bool looked; if(!looked){ looked=true; if(void*l=dlopen("libandroid.so",2)){ bright=(decltype(bright))dlsym(l,"ASurfaceTransaction_setExtendedRangeBrightness"); space=(decltype(space))dlsym(l,"ASurfaceTransaction_setBufferDataSpace"); } LOG("brighter than white: %s",bright&&space?"possible":"not with this Android"); }
  if(!bright||!space)return; if((o>1)!=(over[i]>1)){ static int said; if(said++<20)LOG("layer %u: HDR %s",i,o>1?"on":"off"); } over[i]=o; space(t,s,o>1?0x18810000:0); bright(t,s,o,o); } // 0x18810000: sRGB that may go beyond its white
struct Held{ u32 n; int w,h; DLayer l[D_MAXL]; }; static DLayer now_l[D_MAXL]; static u32 now_n; static Held*slept; static int pace;
static Held*hold(){ sl.lock(); Held*q=nullptr; if(now_n){ q=new Held; q->w=W; q->h=H; for(u32 i=0;i<now_n;i++){ DLayer&d=now_l[i]; if(!(d.flags&1)&&!buf_get(d.ino,1))continue; q->l[q->n++]=d; } } sl.unlock(); return q; }
static void let_go(Held*q){ if(!q)return; for(u32 i=0;i<q->n;i++)if(!(q->l[i].flags&1))buf_drop(q->l[i].ino,1,false); delete q; }
static void paint(Held*q,u32*out,int w,int h){ for(u32 i=0;i<q->n;i++){ DLayer&d=q->l[i]; if(d.dst[2]<=0||d.dst[3]<=0)continue; Buf*b=d.flags&1?nullptr:buf_get(d.ino,0); AHBDesc a; void*mem=nullptr; if(!(d.flags&1)){ if(!b)continue; AHardwareBuffer_describe(b->b,&a); if((a.format!=1&&a.format!=2&&a.format!=0x2b)||AHardwareBuffer_lock(b->b,2,-1,nullptr,&mem)){ static int said; if(said++<5)LOG("picture: a layer of format %u is left out",a.format); continue; } }
  float kx=(float)q->w/(float)w,ky=(float)q->h/(float)h,sx=(float)d.crop[2]/(float)d.dst[2],sy=(float)d.crop[3]/(float)d.dst[3]; for(int y=0;y<h;y++){ float py=((float)y+.5f)*ky-(float)d.dst[1]; if(py<0||py>=(float)d.dst[3])continue; for(int x=0;x<w;x++){ float px=((float)x+.5f)*kx-(float)d.dst[0]; if(px<0||px>=(float)d.dst[2])continue; u32 c[4]={d.color&255,d.color>>8&255,d.color>>16&255,255};
      if(mem){ u32 s[4]={}; for(int j=0;j<9;j++){ int ux=d.crop[0]+(int)((px+(float)(j%3-1)*kx/3)*sx),uy=d.crop[1]+(int)((py+(float)(j/3-1)*ky/3)*sy); if(ux<0)ux=0; if(uy<0)uy=0; if(ux>=(int)a.stride)ux=(int)a.stride-1; if(uy>=(int)a.h)uy=(int)a.h-1; u32 v=((u32*)mem)[(size_t)uy*a.stride+(size_t)ux]; if(a.format==0x2b){ s[0]+=v>>2&255; s[1]+=v>>12&255; s[2]+=v>>22&255; s[3]+=(v>>30)*85; } else { s[0]+=v&255; s[1]+=v>>8&255; s[2]+=v>>16&255; s[3]+=v>>24; } } for(int k=0;k<4;k++)c[k]=s[k]/9; if(d.flags&2||a.format==2)c[3]=255; }
      u32 al=(u32)(d.alpha*256),o=out[y*w+x],left=256-(c[3]*al>>8)*256/255,r=0; for(int k=0;k<3;k++){ u32 was=o>>(16-8*k)&255,v=(c[k]*(d.flags&1?c[3]*al/255:al)+was*left)>>8; r|=(v>255?255:v)<<(16-8*k); } out[y*w+x]=r|0xff000000; } } if(mem)AHardwareBuffer_unlock(b->b,nullptr); } }
struct Flight{ DTimeline*timeline; u64 seq,epoch; bool strict; int n; struct{ SC*s; u64 old; }l[D_MAXL]; };
// Count distinct Android latches. A repeated latch time means multiple
// transactions were picked up together. Keep gaps, including idle intervals.
static u64 latched;
static void measure_latch(Stats*st,u64 epoch){
  static Lk lock;
  static u64 session,last;
  i64_ time=ASurfaceTransactionStats_getLatchTime(st);
  if(time<=0)return;
  u64 now=(u64)time;
  lock.lock();
  if(epoch>session||(epoch==session&&now>last)){
    __atomic_add_fetch(&latched,1,__ATOMIC_RELAXED);
    session=epoch;
    last=now;
  }
  lock.unlock();
}
#if PIXEL_PRESENT_TRACE
extern "C" void pixel_present_trace(void*,u64,u64);
#endif
static void complete(void*p,Stats*st){
  Flight*f=(Flight*)p; bool released=true;
  if(f->strict)measure_latch(st,f->epoch);
#if PIXEL_PRESENT_TRACE
  if(f->strict)pixel_present_trace(st,f->epoch,f->seq);
#endif
  for(int i=0;i<f->n;i++){
    int fd=ASurfaceTransactionStats_getPreviousReleaseFenceFd(st,f->l[i].s);
    ASurfaceControl_release(f->l[i].s);
    if(fd>=0){
      pollfd q={fd,1,0}; int result;
      do result=poll(&q,1,f->strict?1000:100); while(result<0&&*__errno()==4);
      if(f->strict&&(result!=1||!(q.rev&1)||(q.rev&0x38)))released=false;
      close(fd);
    }
    if(f->l[i].old)buf_drop(f->l[i].old,1,false);
  }
  if(f->timeline)released=f->timeline->release(f->timeline,f->seq,released);
  if(!released)LOG("release fence failed on frame %llu",(unsigned long long)f->seq);
  tell(released?D_DONE:D_FAILED,f->seq,f->epoch); delete f;
}
// Every picture gets a refresh of the panel of its own. Given to Android as soon as they were finished, a fifth of the pictures of a fluent movement came in pairs for the
// same refresh: Android dropped the first of the two and the next refresh had none.
static u64 beat_at,beat_len=8333333,slot,refresh_period,surface_generation;
static msh_display::DisplayQueue displayQueue;
static void refresh_changed(i64_ ns,void*){
#if PIXEL_PRESENT_TRACE
  LOG("Pixel refresh period %lld ns",(long long)ns);
#endif
  if(ns>0)__atomic_store_n(&refresh_period,u64(ns),__ATOMIC_RELEASE);
}
static u64 next_slot(bool queued){
  sl.lock();
  timespec x; clock_gettime(1,&x);
  u64 now=(u64)x.s*1000000000+(u64)x.n;
  u64 b=__atomic_load_n(&beat_at,__ATOMIC_ACQUIRE),l=__atomic_load_n(&beat_len,__ATOMIC_RELAXED);
  u64 active=__atomic_load_n(&refresh_period,__ATOMIC_ACQUIRE);
  auto s=msh_display::schedule(now,b,l,slot,HZ,queued,active);
  slot=s.target;
  u64 desired=s.desired;
  sl.unlock();
  if(s.wait>=1000)usleep((u32)(s.wait/1000));
  return desired;
}
// The picture goes to Android only when the GPU has finished it: with the fence alone the panel showed pictures that were still being drawn (flicker that no recording shows).
#if PIXEL_FRAME_CHECK
extern "C" void pixel_check_buffer(void*,unsigned long long,int,int);
#endif
static void show(DMsg&m,int*fds,int nf,u64 epoch,bool strict,DTimeline*timeline){
#if PIXEL_FRAME_CHECK
  AHB*inspect=nullptr;
  int inspectW=0,inspectH=0;
#endif
  if(timeline){
    // Publish an unsignalled sync_file first. The producer can prepare
    // its next frame but may only reuse the previous buffer on completion.
    int fd=timeline->enqueue(timeline,m.seq);
    if(fd<0){
      for(int j=0;j<nf;j++)close(fds[j]);
      LOG("timeline export failed at frame %llu",(unsigned long long)m.seq);
      tell(D_FAILED,m.seq,epoch);
      return;
    }
    DMsg reply; memset(&reply,0,D_HEAD); reply.type=D_PENDING; reply.seq=m.seq;
    cl.lock();
    bool sent=comp>=0&&epoch==display_epoch&&put(comp,reply,D_HEAD,fd);
    cl.unlock(); close(fd);
    if(!sent){
      timeline->release(timeline,m.seq,false);
      for(int j=0;j<nf;j++)close(fds[j]);
      tell(D_FAILED,m.seq,epoch);
      return;
    }
  }
  for(int i=0;i<nf;i++){
    pollfd q={fds[i],1,0}; int result;
    do result=poll(&q,1,1000); while(result<0&&*__errno()==4);
    if(strict&&(result!=1||!(q.rev&1)||(q.rev&0x38))){
      for(int j=0;j<nf;j++)close(fds[j]);
      if(timeline)timeline->release(timeline,m.seq,false);
      LOG("acquire fence failed on frame %llu",(unsigned long long)m.seq);
      tell(D_FAILED,m.seq,epoch);
      return;
    }
  }
  int rate=__atomic_load_n(&pace,__ATOMIC_ACQUIRE);
  if(rate&&rate*2<=HZ){ static u64 before; timespec x; clock_gettime(1,&x); u64 at=(u64)x.s*1000000000+(u64)x.n,next=before+1000000000/(u32)rate; if(next>at&&next-at<100000000){ usleep((u32)((next-at)/1000)); at=next; } before=at; } // small, in the app's pages: HarmonyOS waits with the next picture until this one was taken
  // Pacing must not block surface replacement or teardown on this lock.
  u64 generation=__atomic_load_n(&surface_generation,__ATOMIC_ACQUIRE);
  u64 desired=next_slot(timeline!=nullptr);
  sl.lock(); if(!visible||!root){ sl.unlock(); for(int i=0;i<nf;i++)close(fds[i]);
    bool ok=!timeline||timeline->release(timeline,m.seq,true);
    tell(ok?D_DONE:D_FAILED,m.seq,epoch); return; }
  bool policyChanged=displayQueue.configure(timeline!=nullptr,slot==0);
  Tx*t=ASurfaceTransaction_create(); Flight*f=new Flight; f->timeline=timeline; f->seq=m.seq; f->epoch=epoch; f->strict=strict; bool used[D_MAXL+1]={}; if(m.n>D_MAXL)m.n=D_MAXL; if(!__atomic_fetch_add(&frames,1,__ATOMIC_RELAXED))LOG("first picture: %u layers",m.n); now_n=m.n; memcpy(now_l,m.l,m.n*sizeof(DLayer));
  for(u32 i=0;i<m.n;i++){ DLayer&d=m.l[i]; SC*s=sc[i]; Buf*b=d.flags&1?nullptr:buf_get(d.ino,1); int fence=d.fence>=0&&d.fence<nf?d.fence:-1; if(!b&&!(d.flags&1)){ static int said; if(said++<10)LOG("unknown buffer %llu",(unsigned long long)d.ino); continue; }
#if PIXEL_FRAME_CHECK
    if(m.n==1&&b&&d.crop[0]==0&&d.crop[1]==0){
      inspect=b->b; inspectW=d.crop[2]; inspectH=d.crop[3];
    }
#endif
    if(policyChanged||!shown[i]){
      ASurfaceTransaction_setEnableBackPressure(t,s,displayQueue.active);
      if(!shown[i])displayQueue.configure(displayQueue.active,true);
    }
    ASurfaceTransaction_setZOrder(t,s,(int)i+1); if(!shown[i]){ ASurfaceTransaction_setVisibility(t,s,1); shown[i]=true; ASurfaceTransaction_setFrameRate(t,s,(float)(pace?pace:HZ),0); } f->l[f->n].s=s; f->l[f->n++].old=onsc[i];
    if(b){ ARect src={d.crop[0],d.crop[1],d.crop[0]+d.crop[2],d.crop[1]+d.crop[3]},dst={d.dst[0],d.dst[1],d.dst[0]+d.dst[2],d.dst[1]+d.dst[3]}; int fd=-1; if(fence>=0){ fd=fds[fence]; fds[fence]=-1; } ASurfaceTransaction_setBuffer(t,s,b->b,fd); ASurfaceTransaction_setGeometry(t,s,src,dst,0); ASurfaceTransaction_setBufferTransparency(t,s,d.flags&2?2:1); ASurfaceTransaction_setBufferAlpha(t,s,d.alpha); light(t,s,i,d.over); onsc[i]=d.ino; }
    else { ASurfaceTransaction_setBuffer(t,s,nullptr,-1); ASurfaceTransaction_setColor(t,s,(d.color&255)/255.f,(d.color>>8&255)/255.f,(d.color>>16&255)/255.f,d.alpha,0); onsc[i]=0; } used[i]=true; }
  for(int i=0;i<D_MAXL;i++)if(!used[i]&&shown[i]){ ASurfaceTransaction_setVisibility(t,sc[i],0); ASurfaceTransaction_setBuffer(t,sc[i],nullptr,-1); f->l[f->n].s=sc[i]; f->l[f->n++].old=onsc[i]; onsc[i]=0; shown[i]=false; }
  // A replacement Surface may be installed before Android calls complete().
  for(int i=0;i<f->n;i++)ASurfaceControl_acquire(f->l[i].s);
  if(generation!=surface_generation)desired=0;
  else desired=displayQueue.requested(desired);
  if(desired)ASurfaceTransaction_setDesiredPresentTime(t,(long)desired); ASurfaceTransaction_setOnComplete(t,f,complete); ASurfaceTransaction_apply(t); ASurfaceTransaction_delete(t);
#if PIXEL_FRAME_CHECK
  // Inspect the new layer after submit. The display lock keeps this
  // buffer pinned until we are done. The GPU has finished its writes.
  pixel_check_buffer(inspect,m.seq,inspectW,inspectH);
#endif
  sl.unlock(); for(int i=0;i<nf;i++)if(fds[i]>=0)close(fds[i]); }
// A new surface shows at once what the last one showed: HarmonyOS itself draws again only when something changes.
static void again(){ Tx*t=ASurfaceTransaction_create(); for(u32 i=0;i<now_n;i++){ DLayer&d=now_l[i]; SC*c=sc[i]; Buf*b=d.flags&1?nullptr:buf_get(d.ino,1); if(!c||(!b&&!(d.flags&1)))continue; ASurfaceTransaction_setZOrder(t,c,(int)i+1); ASurfaceTransaction_setVisibility(t,c,1); ASurfaceTransaction_setEnableBackPressure(t,c,displayQueue.active); ASurfaceTransaction_setFrameRate(t,c,(float)(pace?pace:HZ),0); shown[i]=true;
    if(b){ ARect src={d.crop[0],d.crop[1],d.crop[0]+d.crop[2],d.crop[1]+d.crop[3]},dst={d.dst[0],d.dst[1],d.dst[0]+d.dst[2],d.dst[1]+d.dst[3]}; ASurfaceTransaction_setBuffer(t,c,b->b,-1); ASurfaceTransaction_setGeometry(t,c,src,dst,0); ASurfaceTransaction_setBufferTransparency(t,c,d.flags&2?2:1); ASurfaceTransaction_setBufferAlpha(t,c,d.alpha); light(t,c,i,d.over); onsc[i]=d.ino; }
    else ASurfaceTransaction_setColor(t,c,(d.color&255)/255.f,(d.color>>8&255)/255.f,(d.color>>16&255)/255.f,d.alpha,0); } ASurfaceTransaction_apply(t); ASurfaceTransaction_delete(t); }
// Only the Choreographer thread touches these two state machines.
static msh_display::FramePump frame_pump;
static msh_display::BeatDivider beat_divider;
static void beat(u64 t,void*c);
static void arm_beat(void*c){
  if(frame_pump.arm(__atomic_load_n(&visible,__ATOMIC_ACQUIRE)))
    AChoreographer_postFrameCallback64(c,beat,c);
}
static void beat(u64 t,void*c){
  frame_pump.arrived();
  if(!__atomic_load_n(&visible,__ATOMIC_ACQUIRE)){ beat_divider.reset(); return; }
  arm_beat(c);
  u64 delta=t-__atomic_load_n(&beat_at,__ATOMIC_RELAXED);
  if(delta>4000000&&delta<45000000)__atomic_store_n(&beat_len,delta,__ATOMIC_RELAXED);
  __atomic_store_n(&beat_at,t,__ATOMIC_RELEASE);
  u64 period=__atomic_load_n(&refresh_period,__ATOMIC_ACQUIRE);
  if(period<4000000||period>25000000)period=__atomic_load_n(&beat_len,__ATOMIC_RELAXED);
  u32 per=(u32)((1000000000+period/2)/period);
  u32 rate=(u32)__atomic_load_n(&pace,__ATOMIC_RELAXED);
  if(beat_divider.tick(per,rate))tell(D_VSYNC,t,0,per);
}
// Hardly any work, but the picture waits for it: like Android's own display threads (nice -8)
static void quick(){ syscall(140,0,0,-8); }
static void*beats(void*){
  quick(); void*l=ALooper_prepare(0); void*c=AChoreographer_getInstance();
  AChoreographer_registerRefreshRateCallback(c,refresh_changed,nullptr);
  sl.lock(); beat_looper=l; sl.unlock();
  for(;;){
    if(!__atomic_load_n(&visible,__ATOMIC_ACQUIRE))beat_divider.reset();
    arm_beat(c);
    ALooper_pollOnce(-1,nullptr,nullptr,nullptr);
  }
  return nullptr;
}
// ---- those who ask ----
static void alloc(int s,DMsg&m){
  u32 bpp=d_bpp(m.fmt);
  if(m.w<=0 || m.h<=0 || !d_android(m.fmt) || m.stride%bpp ||
     m.stride/bpp<(u32)m.w || m.size<(u64)m.stride*m.h || m.size>=(1ull<<31)){
    put(s,m,D_HEAD,-1);
    return;
  }
  u32 rows=(u32)((m.size+m.stride-1)/m.stride); AHBDesc d; memset(&d,0,sizeof d); d.w=m.stride/bpp; d.h=rows; d.layers=1; d.format=d_android(m.fmt); d.usage=(m.seq?0x33:0x22)|0x100|0x200|0x800; AHB*b=nullptr; int fd=-1,e=AHardwareBuffer_allocate(&d,&b); if(!e){ AHardwareBuffer_describe(b,&d); const NH*h=AHardwareBuffer_getNativeHandle(b); u64 st[32]; if(d.stride*bpp==m.stride&&h&&h->numFds>0&&!fstat(h->data[0],st)){ fd=h->data[0]; Buf*q=new Buf; q->ino=st[1]; q->b=b; q->w=(u32)m.w; q->h=(u32)m.h; bl.lock(); q->next=bufs[q->ino&255]; bufs[q->ino&255]=q; nbuf++; bl.unlock(); m.seq=q->ino; } else { LOG("%dx%d format %u: row of %u bytes, wanted %u",m.w,m.h,m.fmt,d.stride*bpp,m.stride); AHardwareBuffer_release(b); } } else LOG("%dx%d format %u: %d",m.w,m.h,m.fmt,e); put(s,m,D_HEAD,fd); }
// ---- sound: AAudio takes the samples straight out of the memory shared with HarmonyOS' driver (protocol/pcm.h) ----
struct Snd{ DRing*r; size_t len; AA*a; u32 fb,rate,part,least,most,skips,calls,dry,xruns,cap; long calm; bool on,cut; };
// How much lies ready between HarmonyOS and Android: three parts of 20 ms. Each time it was not enough one more, and after a quiet minute one less, but never again as little as was too little.
static void depth(Snd*q,bool dry){ DRing*r=q->r; const u32 f=__atomic_load_n(&r->fill,__ATOMIC_RELAXED); if(dry){ q->dry++; if(q->cut){ q->least=f+q->part<q->most?f+q->part:q->most; q->cut=false; } if(f+q->part<=q->most)__atomic_store_n(&r->fill,f+q->part,__ATOMIC_RELEASE); q->calm=0; } else if(q->calm>(long)q->rate*60){ q->calm=0; if(f>=q->least+q->part){ __atomic_store_n(&r->fill,f-q->part,__ATOMIC_RELEASE); q->cut=true; } } }
static int feed(AA*a,void*p,void*out,int n){ Snd*q=(Snd*)p; DRing*r=q->r; u8*o=(u8*)out,*d=(u8*)r+msh_pcm::dataOffset; u32 sk=__atomic_load_n(&r->skips,__ATOMIC_ACQUIRE),rd=__atomic_load_n(&r->rd,__ATOMIC_RELAXED); const u32 oldRd=rd,oldFill=__atomic_load_n(&r->fill,__ATOMIC_RELAXED); if(sk!=q->skips){ q->skips=sk; if((int)(r->skip-rd)>0)rd=r->skip; q->on=false; }
  u32 have=__atomic_load_n(&r->wr,__ATOMIC_ACQUIRE)-rd,want=(u32)n; const bool last=__atomic_load_n(&r->last,__ATOMIC_ACQUIRE); if(!q->on&&(have+q->part>=oldFill||(have&&last)))q->on=true; if(q->on){ q->calm+=n; u32 k=want<have?want:have; if(k>q->cap)k=q->cap; msh_pcm::read(o,d,q->cap,q->fb,rd,k); o+=(size_t)k*q->fb; rd+=k; want-=k; have-=k; }
  if(want){ memset(o,0,(size_t)want*q->fb); if(q->on&&!last)depth(q,true); q->on=false; } else depth(q,false); if(rd!=oldRd)__atomic_store_n(&r->rd,rd,__ATOMIC_RELEASE);
  auto progress=msh_pcm::playbackProgress(oldRd,rd,oldFill,__atomic_load_n(&r->fill,__ATOMIC_RELAXED),have,q->part,last);
  if(progress.publish)__atomic_add_fetch(&r->tick,1,__ATOMIC_RELEASE);
  if(progress.wake)syscall(98,&r->tick,1,1,nullptr,nullptr,0);
  if(!(q->calls++&15)){ long f,t; if(!AAudioStream_getTimestamp(a,1,&f,&t)){ timespec x; clock_gettime(1,&x); long h=AAudioStream_getFramesWritten(a)+n-(f+(x.s*1000000000+x.n-t)*(long)q->rate/1000000000); __atomic_store_n(&r->hw,h>0&&h<(long)q->rate?(u32)h:0,__ATOMIC_RELAXED); } else __atomic_store_n(&r->hw,(u32)AAudioStream_getBufferSizeInFrames(a),__ATOMIC_RELAXED);
    const u32 xr=(u32)AAudioStream_getXRunCount(a); if(xr>q->xruns){ q->xruns=xr; AAudioStream_setBufferSizeInFrames(a,AAudioStream_getBufferSizeInFrames(a)+AAudioStream_getFramesPerBurst(a)); } } return 0; }
static void lost(AA*,void*p,int e){ Snd*q=(Snd*)p; LOG("sound ends: %s",AAudio_convertResultToText(e)); __atomic_store_n(&q->r->dead,1,__ATOMIC_RELEASE); __atomic_add_fetch(&q->r->tick,1,__ATOMIC_RELEASE); syscall(98,&q->r->tick,1,1,nullptr,nullptr,0); } // the driver connects again, then to where the sound goes now
static void sound_end(Snd*q){ if(!q)return; if(q->a){ AAudioStream_close(q->a); if(q->part)LOG("sound ends: ran dry %u times, Android %u times, %u ms kept ready, %u ms inside Android",q->dry,q->xruns,q->r->fill*1000/q->rate,q->r->hw*1000/q->rate); } if(q->r)munmap(q->r,q->len); delete q; }
// the microphone: what HarmonyOS does not fetch in time is lost, the newest first
static int hear(AA*,void*p,void*in,int n){ Snd*q=(Snd*)p; DRing*r=q->r; const u8*i=(const u8*)in; u8*d=(u8*)r+msh_pcm::dataOffset; u32 w=r->wr,used=w-__atomic_load_n(&r->rd,__ATOMIC_ACQUIRE),room=used<=q->cap?q->cap-used:0,k=(u32)n<room?(u32)n:room; if(k){ msh_pcm::write(d,i,q->cap,q->fb,w,k); __atomic_store_n(&r->wr,w+k,__ATOMIC_RELEASE); __atomic_add_fetch(&r->tick,1,__ATOMIC_RELEASE); syscall(98,&r->tick,1,1,nullptr,nullptr,0); } return 0; }
static Snd*sound(int s,DMsg&m){ const bool mic=m.type==D_MIC; Snd*q=new Snd; int fd=-1,e=-1; u32 bytes=m.fmt==1?2:m.fmt==3?3:4; if(m.w>=8000&&m.w<=384000&&m.h>0&&m.h<=8&&m.fmt>=1&&m.fmt<=4&&m.stride==bytes*(u32)m.h){ u32 cap=1024; while(cap<(u32)m.w/(mic?12:4))cap*=2; q->fb=m.stride; q->rate=(u32)m.w; q->cap=cap; if(!mic){ q->part=m.n&&m.n<=cap/8?m.n:cap/8; q->least=q->part*3; q->most=cap; } q->len=msh_pcm::dataOffset+(size_t)cap*q->fb;
    fd=memfd_create("msh sound",1); void*p=fd>=0&&!ftruncate(fd,(long)q->len)?mmap(nullptr,q->len,3,1,fd,0):(void*)-1; if(p!=(void*)-1){ q->r=(DRing*)p; q->r->cap=cap; q->r->fill=q->least; AAB*b; if(!(e=AAudio_createStreamBuilder(&b))){ AAudioStreamBuilder_setFormat(b,(int)m.fmt); AAudioStreamBuilder_setSampleRate(b,m.w); AAudioStreamBuilder_setChannelCount(b,m.h); if(mic){ AAudioStreamBuilder_setDirection(b,1); AAudioStreamBuilder_setInputPreset(b,5); } else AAudioStreamBuilder_setPerformanceMode(b,12); /* low latency: without it a phone may choose the way made for saving power, 150 ms long, that takes 80 ms at a sip */ AAudioStreamBuilder_setDataCallback(b,mic?hear:feed,q); AAudioStreamBuilder_setErrorCallback(b,lost,q); e=AAudioStreamBuilder_openStream(b,&q->a); if(e)q->a=nullptr; AAudioStreamBuilder_delete(b); if(!e&&!mic){ const int sip=AAudioStream_getFramesPerBurst(q->a); if(sip>0&&(u32)sip>q->part){ q->least=(u32)sip*2+q->part; if(q->least>cap)q->least=cap; q->r->fill=q->least; } /* more than what is there at once would never come whole */ if(sip>0&&AAudioStream_getPerformanceMode(q->a)==12)AAudioStream_setBufferSizeInFrames(q->a,sip*3>m.w/100?sip*3:m.w/100); LOG("sound: Android takes %d frames at a time, %d ready inside it, way %d",sip,AAudioStream_getBufferSizeInFrames(q->a),AAudioStream_getPerformanceMode(q->a)); } if(!e)e=AAudioStream_requestStart(q->a); } } }
  LOG("%s: %d Hz, %d channels, format %u: %s",mic?"microphone":"sound",m.w,m.h,m.fmt,e?AAudio_convertResultToText(e):"open"); if(e){ sound_end(q); q=nullptr; } m.size=q?q->len:0; put(s,m,D_HEAD,q?fd:-1); if(fd>=0)close(fd); return q; }
#include "video.h"
static int off;
// memory for a picture that is never shown (D_PLAIN). The file keeps it, the buffer's own object is not needed.
static void plain(int s,DMsg&m){ AHBDesc d; memset(&d,0,sizeof d); d.w=(u32)m.size; d.h=d.layers=1; d.format=0x21; d.usage=3|0x30|1u<<24; AHB*b=nullptr; int fd=-1,e=m.size&&m.size<1u<<31?AHardwareBuffer_allocate(&d,&b):-22; if(!e){ const NH*h=AHardwareBuffer_getNativeHandle(b); if(h&&h->numFds>0)fd=h->data[0]; } if(fd<0)LOG("%llu bytes: %d",(unsigned long long)m.size,e); put(s,m,D_HEAD,fd); if(b)AHardwareBuffer_release(b); }
static void yuv_layout(int s,DMsg&m){
  using Query=bool(*)(u32,u32,u32,u32*,u32*,u64*,u64*);
  static Query query=nullptr; static Lk lock; lock.lock();
  if(!query)if(void*l=dlopen("libpixelspawn.so",2))query=(Query)dlsym(l,"pixel_yuv_layout");
  auto f=query; lock.unlock();
  m.n=0;m.stride=0;m.seq=0;m.size=0;
  if(f&&m.w>0&&m.h>0&&m.w<=8192&&m.h<=8192){
    u32 stride=0,mode=0;u64 uv=0,size=0;
    if(f((u32)m.w,(u32)m.h,m.fmt,&stride,&mode,&uv,&size)){m.stride=stride;m.n=mode;m.seq=uv;m.size=size;}
  }
  put(s,m,D_HEAD,-1);
}
// ---- vibrator: HarmonyOS' vibrator VDI sends VibMsg packets (protocol/vib.h); a daemon thread in Main.java reads them via vibNext() ----
static msh_native::VibQueue<Lk,ScreenFutex,32> vib_queue;
static u32 vib_conns;
static void vib_push(const VibMsg&q){ vib_queue.push(q); }
static void vib_serve(int s,u32 version){
  __atomic_add_fetch(&vib_conns,1,__ATOMIC_ACQ_REL);
  if(version==msh_vib::compactVersion){
    DMsg reply{}; reply.type=D_VIBRATOR; reply.n=version;
    put(s,reply,D_HEAD,-1,0x4040);
  }
  VibMsg q;
  for(;;){
    iovec v={&q,sizeof q}; msghdr h{}; h.iov=&v; h.iovlen=1;
    ssize_t r; do r=recvmsg(s,&h,0x40000000); while(r<0&&*__errno()==4);
    if(r<=0)break;
    // MSG_TRUNC and MSG_CTRUNC: never read an incomplete record.
    if((h.flags&0x28)||!msh_vib::unpack(q,(size_t)r))break;
    vib_push(q);
  }
  if(__atomic_sub_fetch(&vib_conns,1,__ATOMIC_ACQ_REL)==0){ VibMsg stop{}; stop.op=VIB_STOP; vib_push(stop); }
}
J int Java_moe_n4tsu_ash_Main_vibNext(void**env,void*,void*out,int cap){
  VibMsg q;
  vib_queue.pop(q);
  if(q.count>VIB_MAX_STEPS||q.overflow)return 0;
  int cnt=(int)q.count,len=8+cnt*3;
  if(cap<len||!out)return 0;
  int b[8+VIB_MAX_STEPS*3];
  b[0]=(int)q.op; b[1]=(int)q.duration; b[2]=q.amplitude; b[3]=q.effect; b[4]=cnt;
  b[5]=(int)q.session; b[6]=(int)q.sent_ns; b[7]=(int)(q.sent_ns>>32);
  for(int i=0;i<cnt;i++){ b[8+i]=(int)q.durations[i]; b[8+cnt+i]=q.amplitudes[i]; b[8+cnt*2+i]=q.frequencies[i]; }
  ((void(*)(void*,void*,int,int,const int*))((void**)*env)[211])(env,out,0,len,b);
  return len;
}
static void*serve(void*p){ DTimeline*timeline=nullptr; u64 epoch=0; bool strict=false; int s=(int)(long)p; DMsg*m=new DMsg; Snd*snd=nullptr; int fds[D_MAXL+1]; for(;;){ int n=get(s,*m,fds,D_MAXL+1); if(n<0)break; if(m->type==D_ALLOC)alloc(s,*m); else if(m->type==D_PLAIN)plain(s,*m); else if(m->type==D_YUV_LAYOUT)yuv_layout(s,*m); else if(m->type==D_POWER){ if(m->n&&!__atomic_load_n(&off,__ATOMIC_ACQUIRE))let_go(__atomic_exchange_n(&slept,hold(),__ATOMIC_ACQ_REL)); __atomic_store_n(&off,int(m->n!=0),__ATOMIC_RELEASE); LOG("HarmonyOS' screen: %s",m->n?"off":"on"); } else if(m->type==D_AUDIO||m->type==D_MIC){ sound_end(snd); snd=sound(s,*m); } else if(m->type==D_CAMERA){ static void(*go)(int); if(!go)if(void*l=dlopen("libcam.so",2))go=(void(*)(int))dlsym(l,"cam_serve"); for(int i=0;i<n;i++)close(fds[i]); if(go)go(s); break; } else if(m->type==D_VIBRATOR){ for(int i=0;i<n;i++)close(fds[i]); vib_serve(s,m->n); break; } else if(m->type==D_VULKAN){
    for(int i=0;i<n;i++)close(fds[i]);
    static void(*start)(int,u64);
    if(!start)if(void*l=dlopen("libpixelspawn.so",2))start=(decltype(start))dlsym(l,"pixel_spawn");
    if(start&&!n)start(s,m->seq);
    break;
  } else if(m->type==D_VIDEO){ video(s,*m,n?fds[0]:-1); for(int i=0;i<n;i++)close(fds[i]); break; } else if(m->type==D_FREE)buf_drop(m->seq,0,true); else if(m->type==D_SHOW){ show(*m,fds,n,epoch,strict,timeline); continue; } else if(m->type==D_DISPLAY){ msh_native::waitNonzero<ScreenFutex>(W); strict=m->n==1||m->n==2;
    if(m->n==2&&!timeline){
      if(void*l=dlopen("libpixelspawn.so",2)){
        auto create=(DTimeline*(*)())dlsym(l,"pixel_timeline");
        if(create)timeline=create();
      }
      m->n=timeline?2:1;
      LOG("Android release sync_file %s",timeline?"ready":"unavailable; using acknowledgements");
    }
    m->type=D_HELLO; m->w=W; m->h=H; m->hz=HZ; m->dpi=DPI; put(s,*m,D_HEAD,-1); quick(); cl.lock(); epoch=++display_epoch; comp=s; cl.unlock(); LOG("display driver connected: %dx%d %d Hz",W,H,HZ); } for(int i=0;i<n;i++)close(fds[i]); }
  cl.lock(); if(comp==s)comp=-1; cl.unlock(); if(timeline)timeline->detach(timeline); sound_end(snd); close(s); delete m; return nullptr; }
// Each accept thread owns its listener descriptor until it exits. Replacing
// a guest run wakes the old blocking accept without closing a reused fd.
struct ListenerOps {
  static void interrupt(int fd){ int r; do r=shutdown(fd,2); while(r<0&&*__errno()==4); if(r<0)LOG("listener shutdown: %d",*__errno()); }
  static void closeFd(int fd){ close(fd); }
};
static msh_native::ListenerSlot<Lk,ListenerOps> listeners;
static Lk beats_lock;
static bool beats_started;
static void*door(void*p){
  int l=(int)(long)p;
  while(listeners.current(l)){
    int s=accept4(l,nullptr,nullptr,02000000);
    int e=s<0?*__errno():0;
    if(!listeners.current(l)){ if(s>=0)close(s); break; }
    if(s<0){ if(e!=4)usleep(10000); continue; }
    u32 who[3]={0,~0u,0},n=12;
    getsockopt(s,1,17,who,&n);
    long t;
    if(who[1]!=getuid()||pthread_create(&t,nullptr,serve,(void*)(long)s))close(s);
    else pthread_detach(t);
  }
  listeners.retire(l);
  return nullptr;
}
// the address: the one the runtime makes of MSHDISP (runtime/sys.cc, sun()), with the number of this run of HarmonyOS in it
J int Java_moe_n4tsu_ash_Main_listen(void*,void*,long magic){
  int l=socket(1,5|02000000,0);
  if(l<0)return *__errno();
  struct{ unsigned short fam; char p[108]; }a{};
  a.fam=1; a.p[1]='m';
  for(int i=0;i<8;i++)a.p[2+i]="0123456789abcdef"[(u64)magic>>(60-4*i)&15];
  size_t k=strlen(MSHDISP); memcpy(a.p+10,MSHDISP,k);
  if(bind(l,&a,(u32)(2+10+k))||listen(l,64)){ int e=*__errno(); close(l); LOG("listen: %d",e); return e; }
  int error=listeners.install(l,[](int fd){
    long t; int e=pthread_create(&t,nullptr,door,(void*)(long)fd);
    if(!e)pthread_detach(t);
    return e;
  });
  if(error){ LOG("listener thread: %d",error); return error; }
  beats_lock.lock();
  if(!beats_started){
    long t; error=pthread_create(&t,nullptr,beats,nullptr);
    if(!error){ beats_started=true; pthread_detach(t); }
  }
  beats_lock.unlock();
  if(error)LOG("frame clock thread: %d",error);
  return error;
}
J int Java_moe_n4tsu_ash_Main_asleep(void*,void*){ return __atomic_load_n(&off,__ATOMIC_ACQUIRE); }
// HarmonyOS has ended: nobody will ask for its buffers again
J void Java_moe_n4tsu_ash_Main_forget(void*,void*){ let_go(__atomic_exchange_n(&slept,(Held*)nullptr,__ATOMIC_ACQ_REL)); sl.lock(); now_n=0; sl.unlock(); bl.lock(); int n=0; for(auto&h:bufs)for(Buf**p=&h;*p;){ Buf*b=*p; b->dead=true; if(b->pins>0){ p=&b->next; continue; } *p=b->next; nbuf--; n++; AHardwareBuffer_release(b->b); delete b; } u32 pinned=nbuf; bl.unlock(); __atomic_store_n(&off,0,__ATOMIC_RELEASE); __atomic_store_n(&frames,0,__ATOMIC_RELAXED); LOG("%d buffers of the last run let go, %u still shown",n,pinned); }
J long Java_moe_n4tsu_ash_Main_hold(void*,void*,unsigned char asleep){ return (long)(asleep?__atomic_exchange_n(&slept,(Held*)nullptr,__ATOMIC_ACQ_REL):hold()); }
J void Java_moe_n4tsu_ash_Main_shot(void**env,void*,long held,void*to,int w,int h){ Held*q=(Held*)held; size_t n=(size_t)w*(size_t)h*4; u32*o=(u32*)operator new(n); for(size_t i=0;i<n/4;i++)o[i]=0xff000000; paint(q,o,w,h); let_go(q); ((void(*)(void*,void*,int,int,const int*))((void**)*env)[211])(env,to,0,w*h,(const int*)o); operator delete(o); } // 211: SetIntArrayRegion
J long Java_moe_n4tsu_ash_Main_frames(void*,void*){ return (long)__atomic_load_n(&frames,__ATOMIC_RELAXED); }
// Count distinct Android latches for the Pixel monitor. Keep submission
// counts for startup state and backends without transaction statistics.
J long Java_moe_n4tsu_ash_Main_latched(void*,void*){
  u64 n=__atomic_load_n(&latched,__ATOMIC_RELAXED);
  return (long)(n?n:__atomic_load_n(&frames,__ATOMIC_RELAXED));
}
J void Java_moe_n4tsu_ash_Main_surface(void*env,void*,void*surface,int w,int h,int hz,int dpi,int outputW,int outputH){ sl.lock(); __atomic_add_fetch(&surface_generation,1,__ATOMIC_RELEASE); __atomic_store_n(&visible,false,__ATOMIC_RELEASE); slot=0; if(root){ Tx*t=ASurfaceTransaction_create(); ASurfaceTransaction_reparent(t,root,nullptr); ASurfaceTransaction_apply(t); ASurfaceTransaction_delete(t); for(int i=0;i<D_MAXL;i++){ ASurfaceControl_release(sc[i]); sc[i]=nullptr; if(onsc[i])buf_drop(onsc[i],1,false); onsc[i]=0; shown[i]=false; over[i]=0; } ASurfaceControl_release(root); root=nullptr; } if(surface){ Win*n=ANativeWindow_fromSurface(env,surface); root=ASurfaceControl_createFromWindow(n,"msh");
    // Scale the common parent, so adjacent layers keep the same boundary.
    // Retain native (= guest) dimensions for snapshots and the mini preview.
    if(root&&w>0&&h>0&&outputW>0&&outputH>0&&(w!=outputW||h!=outputH)){
      Tx*t=ASurfaceTransaction_create();
      ASurfaceTransaction_setScale(t,root,(float)outputW/w,(float)outputH/h);
      ASurfaceTransaction_apply(t);
      ASurfaceTransaction_delete(t);
    }
    if(root)for(auto&s:sc)s=ASurfaceControl_create(root,"msh layer"); ANativeWindow_release(n); if(!W){ H=h; HZ=hz; DPI=dpi; msh_native::publish<ScreenFutex>(W,w); }
    __atomic_store_n(&pace,hz,__ATOMIC_RELEASE);
    __atomic_store_n(&visible,root!=nullptr,__ATOMIC_RELEASE); if(root&&beat_looper)ALooper_wake(beat_looper); if(root&&now_n)again(); LOG("surface %dx%d %d Hz",w,h,hz); } sl.unlock(); }
