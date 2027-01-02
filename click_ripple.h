#pragma once
#include "water_wave.h"

// The native pointer still belongs to Windows. Only the travelling annulus is
// presented in a separate click-through surface. All window, capture and GDI
// work runs on its owner thread, never on the input or cursor animation path.
namespace water {
struct Bitmap {
 HDC dc=NULL;
 HBITMAP image=NULL;
 HGDIOBJ old=NULL;
 unsigned *data=NULL;
 bool open(int side){
  BITMAPINFO info={};
  BITMAPINFOHEADER &h=info.bmiHeader;
  h.biSize=sizeof(h);h.biWidth=side;h.biHeight=-side;
  h.biPlanes=1;h.biBitCount=32;h.biCompression=BI_RGB;
  dc=CreateCompatibleDC(NULL);
  void *p=NULL;
  if(dc)image=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&p,NULL,0);
  if(image)old=SelectObject(dc,image);
  data=static_cast<unsigned*>(p);
  return data&&old&&old!=HGDI_ERROR;
 }
 void close(){
  if(dc&&old&&old!=HGDI_ERROR)SelectObject(dc,old);
  if(image)DeleteObject(image);
  if(dc)DeleteDC(dc);
  data=NULL;old=NULL;image=NULL;dc=NULL;
 }
};
struct Drop {POINT point;double start,scale,interval;Parameters params;};
struct Surface {
 HWND window=NULL;
 bool visible=false;
 static LRESULT CALLBACK proc(HWND w,UINT m,WPARAM a,LPARAM b){
  if(m==WM_NCHITTEST)return HTTRANSPARENT;
  if(m==WM_MOUSEACTIVATE)return MA_NOACTIVATE;
  if(m==WM_ERASEBKGND)return 1;
  if(m==WM_CLOSE||m==0x02E0)return 0;
  return DefWindowProcW(w,m,a,b);
 }
 static bool exclude(HWND w){
  // Before Windows 10 2004 this flag could produce a black rectangle.
  // On an unsupported compositor leave both the desktop and the cursor alone.
  OSVERSIONINFOEXW ver={};ver.dwOSVersionInfoSize=sizeof(ver);
  ver.dwBuildNumber=19041;
  DWORDLONG mask=VerSetConditionMask(0,VER_BUILDNUMBER,VER_GREATER_EQUAL);
  if(!VerifyVersionInfoW(&ver,VER_BUILDNUMBER,mask))return false;
  typedef BOOL (WINAPI *SetFn)(HWND,DWORD);
  typedef BOOL (WINAPI *GetFn)(HWND,DWORD*);
  HMODULE user=GetModuleHandleW(L"user32.dll");
  SetFn setAffinity=(SetFn)GetProcAddress(user,"SetWindowDisplayAffinity");
  GetFn getAffinity=(GetFn)GetProcAddress(user,"GetWindowDisplayAffinity");
  DWORD flag=0;
  return setAffinity&&getAffinity&&setAffinity(w,0x11)&&getAffinity(w,&flag)&&flag==0x11;
 }
 bool upload(HDC image,POINT dest,POINT origin,int width,int height){
  SIZE size={width,height};
  BLENDFUNCTION blend={AC_SRC_OVER,0,255,AC_SRC_ALPHA};
  return UpdateLayeredWindow(window,NULL,&dest,&size,image,&origin,0,&blend,ULW_ALPHA)!=FALSE;
 }
 bool create(HDC empty){
  if(window)return true;
  WNDCLASSW wc={};wc.hInstance=GetModuleHandleW(NULL);
  wc.lpfnWndProc=proc;wc.lpszClassName=L"Waterdrop.ClickWave";
  if(!RegisterClassW(&wc)&&GetLastError()!=ERROR_CLASS_ALREADY_EXISTS)return false;
  window=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_TOPMOST|WS_EX_TRANSPARENT|WS_EX_LAYERED|WS_EX_NOACTIVATE,
   wc.lpszClassName,L"",WS_DISABLED|WS_POPUP,0,0,1,1,NULL,NULL,wc.hInstance,NULL);
  if(!window)return false;
  if(!upload(empty,POINT{},POINT{},1,1)||!exclude(window)){
   DestroyWindow(window);window=NULL;return false;
  }
  return true;
 }
 void hide(){
  if(visible)ShowWindow(window,SW_HIDE);
  visible=false;
 }
 ~Surface(){if(window)DestroyWindow(window);}
 bool present(HDC image,const RECT &out,POINT origin){
  if(!upload(image,POINT{out.left,out.top},origin,out.right-out.left,out.bottom-out.top))return false;
  if(!visible){
   if(!SetWindowPos(window,HWND_TOPMOST,0,0,0,0,SWP_SHOWWINDOW|SWP_NOSIZE|SWP_NOMOVE|
       SWP_NOACTIVATE|SWP_NOOWNERZORDER|SWP_NOSENDCHANGING))return false;
   visible=true;
  }
  return true;
 }
};
// Partition the visible region into disjoint patches. Nearby fronts share
// one capture and one output window. Distant clicks do not turn into a
// screen-size capture. Tile boundaries clip only output, never the optics.
struct Patches {
 enum { Max=4*Field::Capacity };
 RECT bounds[Max];
 int count=0;
 void include(RECT a){
  for(int i=0;i<count;){
   RECT b=bounds[i];
   if(a.left>=b.right||b.left>=a.right||a.top>=b.bottom||b.top>=a.bottom){++i;continue;}
   RECT merged;
   UnionRect(&merged,&a,&b);a=merged;
   bounds[i]=bounds[--count];
   i=0;
  }
  bounds[count++]=a;
 }
 static int cell(int x,int origin){
  int d=x-origin;
  return x-((d%Field::Tile+Field::Tile)%Field::Tile);
 }
 void cover(const Wave &wave,const RECT &screen,POINT anchor){
  const int r=wave.outer-1;
  RECT area={wave.x-r,wave.y-r,wave.x+r+1,wave.y+r+1},clipped;
  if(!IntersectRect(&clipped,&screen,&area))return;
  // Diameter <= Tile, so each wave contributes at most four rectangles.
  int x0=cell(clipped.left,anchor.x),y0=cell(clipped.top,anchor.y);
  for(int y=y0;y<clipped.bottom;y+=Field::Tile)
   for(int x=x0;x<clipped.right;x+=Field::Tile){
    RECT tile={x,y,x+Field::Tile,y+Field::Tile},part;
    if(IntersectRect(&part,&clipped,&tile))include(part);
   }
 }
};

// All output windows share a pair of scratch bitmaps. UpdateLayeredWindow
// takes its own copy. Neither the number of clicks nor the monitor span
// multiplies the size of the desktop sampling buffers.
struct WaterSurface {
 Field field;
 Surface layers[Patches::Max];
 Bitmap source,overlay;
 POINT anchor={};
 int side=0,shown=0;
 bool dirty=false;
 void clear(){
  if(!dirty)return;
  GdiFlush();
  SecureZeroMemory(source.data,side*side*sizeof(unsigned));
  SecureZeroMemory(overlay.data,side*side*sizeof(unsigned));
  dirty=false;
 }
 void release(){
  clear();
  source.close();overlay.close();side=0;
 }
 void hide(){
  while(shown)layers[--shown].hide();
  clear();
 }
 ~WaterSurface(){hide();release();}
 bool reserve(int size){
  if(side>=size)return true;
  release();
  side=(size+127)&~127;
  if(!source.open(side)||!overlay.open(side)){release();return false;}
  return true;
 }
 bool paint(HDC screen,const RECT &desktop,const RECT &out,Surface &layer){
  const int pad=Field::Guard;
  int l=std::max<LONG>(desktop.left,out.left-pad);
  int t=std::max<LONG>(desktop.top,out.top-pad);
  int w=std::min<LONG>(desktop.right,out.right+pad)-l;
  int h=std::min<LONG>(desktop.bottom,out.bottom+pad)-t;
  if(w<2||h<2||w>side||h>side)return false;
  dirty=true;
  memset(overlay.data,0,side*h*sizeof(unsigned));
  if(!layer.create(overlay.dc))return false;
  BOOL copied=BitBlt(source.dc,0,0,w,h,screen,l,t,SRCCOPY|CAPTUREBLT);
  BOOL flushed=GdiFlush();
  if(!copied||!flushed)return false;
  field.draw(source.data,side,w,h,l,t,overlay.data,side,true);
  return layer.present(overlay.dc,out,POINT{out.left-l,out.top-t});
 }
 bool frame(const Drop *active,int n,double time){
  if(!n){hide();return true;}
  int vx=GetSystemMetrics(SM_XVIRTUALSCREEN),vy=GetSystemMetrics(SM_YVIRTUALSCREEN);
  RECT desktop={vx,vy,vx+GetSystemMetrics(SM_CXVIRTUALSCREEN),vy+GetSystemMetrics(SM_CYVIRTUALSCREEN)};
  if(!shown)anchor=POINT{active[0].point.x-Wave::Limit,active[0].point.y-Wave::Limit};
  field.count=0;
  for(int i=0;i<n;i++){
   const Drop &d=active[i];
   field.add(d.point.x,d.point.y,time-d.start,d.scale,d.params);
  }
  Patches patches;
  for(int i=0;i<field.count;i++)patches.cover(field.waves[i],desktop,anchor);
  if(!patches.count){hide();return true;}
  int size=0;
  for(int i=0;i<patches.count;i++){
   const RECT &r=patches.bounds[i];
   size=std::max(size,int(std::max(r.right-r.left,r.bottom-r.top))+2*Field::Guard);
  }
  if(!reserve(size)){hide();return false;}
  HDC screen=GetDC(NULL);
  if(!screen){hide();return false;}
  bool ok=true;
  for(int i=0;i<patches.count;i++){
   if(!paint(screen,desktop,patches.bounds[i],layers[i])){
    layers[i].hide();ok=false;
   }
  }
  ReleaseDC(NULL,screen);
  while(shown>patches.count)layers[--shown].hide();
  shown=patches.count;
  return ok;
 }
};
class Ripples {
 enum { Slots=Field::Capacity };
 CRITICAL_SECTION lock;
 HANDLE wake=NULL,worker=NULL,quit=NULL;
 Drop pending[Slots];
 int queued=0;
 volatile LONG failed=0;
 static double clockSeconds(){
  LARGE_INTEGER count,freq;
  QueryPerformanceFrequency(&freq);QueryPerformanceCounter(&count);
  return double(count.QuadPart)/freq.QuadPart;
 }
 static DWORD WINAPI threadProc(LPVOID param){
  static_cast<Ripples*>(param)->run();return 0;
 }
 void run(){
  WaterSurface surface;
  Drop active[Slots];
  int live=0;
  typedef HANDLE (WINAPI *TimerFn)(LPSECURITY_ATTRIBUTES,LPCWSTR,DWORD,DWORD);
  TimerFn createTimer=(TimerFn)GetProcAddress(GetModuleHandleW(L"kernel32.dll"),"CreateWaitableTimerExW");
  HANDLE timer=createTimer?createTimer(NULL,NULL,2,TIMER_ALL_ACCESS):NULL;
  HANDLE events[]={quit,wake,timer};
  double next=0.;
  while(WaitForSingleObject(quit,0)==WAIT_TIMEOUT){
   MSG m;
   for(int i=0;i<32&&PeekMessageW(&m,NULL,0,0,PM_REMOVE);i++)DispatchMessageW(&m);
   Drop requests[Slots];
   EnterCriticalSection(&lock);
   int n=queued;queued=0;
   for(int i=0;i<n;i++)requests[i]=pending[i];
   LeaveCriticalSection(&lock);
   double stamp=clockSeconds();
   if(n)next=stamp;
   DWORD timeout=INFINITE,count=2;
   if(stamp>=next){
    // Retire only expired impulses. A very fast input burst must never
    // evict an existing front while it is travelling across the screen.
    int kept=0;
    for(int i=0;i<live;i++)if(stamp-active[i].start<lifetime())active[kept++]=active[i];
    live=kept;
    for(int i=0;i<n&&live<Slots;i++)
     if(stamp-requests[i].start<lifetime())active[live++]=requests[i];
    bool ok=surface.frame(active,live,stamp);
    if(live)InterlockedExchange(&failed,ok?0:1);
    if(live){
     double step=active[0].interval;
     for(int i=1;i<live;i++)step=std::min(step,active[i].interval);
     double end=clockSeconds();
     next+=step;
     if(next<=end)next+=step*(1.+floor((end-next)/step));
    }else next=0.;
   }
   if(next>0.){
    double delay=next-clockSeconds();
    if(delay<=0.)continue;
    LARGE_INTEGER due;due.QuadPart=-(LONGLONG)(delay*1.e7+1.);
    if(timer&&SetWaitableTimer(timer,&due,0,NULL,NULL,FALSE))count=3;
    else timeout=std::max<DWORD>(1,DWORD(delay*1000.));
   }
   DWORD result=MsgWaitForMultipleObjectsEx(count,events,timeout,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
   if(result==WAIT_FAILED||result==WAIT_OBJECT_0)break;
  }
  if(timer)CloseHandle(timer);
 }
public:
 Ripples(){InitializeCriticalSection(&lock);}
 ~Ripples(){stop();DeleteCriticalSection(&lock);}
 bool unavailable(){return InterlockedCompareExchange(&failed,0,0)!=0;}
 void stop(){
  if(worker){SetEvent(quit);WaitForSingleObject(worker,INFINITE);CloseHandle(worker);}
  if(quit)CloseHandle(quit);
  if(wake)CloseHandle(wake);
  worker=wake=quit=NULL;queued=0;InterlockedExchange(&failed,0);
 }
 void press(POINT p,double start,int width,double hz,const Parameters &params){
  if(worker&&WaitForSingleObject(worker,0)!=WAIT_TIMEOUT)stop();
  if(!worker){
   wake=CreateEvent(NULL,FALSE,FALSE,NULL);quit=CreateEvent(NULL,TRUE,FALSE,NULL);
   if(wake&&quit)worker=CreateThread(NULL,0,threadProc,this,0,NULL);
   if(!worker){stop();InterlockedExchange(&failed,1);return;}
  }
  EnterCriticalSection(&lock);
  if(queued<Slots)pending[queued++]=Drop{p,start,sizeFor(width),1./std::max(30.,std::min(hz,120.)),params};
  LeaveCriticalSection(&lock);
  SetEvent(wake);
 }
};
} // namespace water
