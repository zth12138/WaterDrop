#pragma once
#include "liquid.h"
#include "hdr_desktop.h"

// Only this worker owns desktop readback resources. The animation thread
// consumes finished BGRA tiles without waiting for GDI or GPU readback.
class DesktopTile {
 enum { Edge=2*N };
 struct Tile {
  int x,y,w,h;
  ULONGLONG stamp;
  hdr::Route route;
  hdr::Probe probe;
  HMONITOR monitor;
  UINT white,captureMs;
  HWND movingWindow;
  RECT windowAtCapture;
  DWORD rgb[Edge*Edge];
 };
 Tile tiles[3]={};
 // A separate, coarse light field. Publish the sharp tile first so that
 // drawing the next cursor never waits for the wide resample.
 struct Surround {
  enum { W=160,H=120 };
  int x,y,w,h;
  ULONGLONG stamp;
  HMONITOR monitor;
  UINT space;
  DWORD rgb[W*H];
 };
 Surround fields[3]={};
 Surround *scene=&fields[0],*queued=&fields[1],*building=&fields[2];
 bool wantLight=false,lightPending=false,lightLive=false;
 void readLight(HDC mem,const DWORD *bits,POINT p,int vx,int vy,int vw,int vh,unsigned epoch,hdr::Desktop *color){
  // A stable eight-pixel sampling grid keeps stationary windows aligned.
  // Reproject the hotspot every frame between captures.
  int w=min(vw,8*Surround::W),h=min(vh,8*Surround::H);
  int x=vx+max(0,min(vw-w,(int(p.x)-vx+4)/8*8-w/2));
  int y=vy+max(0,min(vh-h,(int(p.y)-vy+4)/8*8-h/2));
  if(color){
   color->cachedBounds(true,p,x,y,w,h);
   if(!color->read(true,x,y,w,h,building->rgb,Surround::W,Surround::H))return;
  }else{
   HDC screen=GetDC(NULL);
   if(!screen)return;
   SetStretchBltMode(mem,HALFTONE);
   SetBrushOrgEx(mem,0,0,NULL);
   BOOL ok=StretchBlt(mem,0,0,Surround::W,Surround::H,screen,x,y,w,h,SRCCOPY|CAPTUREBLT);
   if(!ok)ok=StretchBlt(mem,0,0,Surround::W,Surround::H,screen,x,y,w,h,SRCCOPY);
   BOOL flushed=GdiFlush();
   ReleaseDC(NULL,screen);
   if(!ok||!flushed)return;
   for(int j=0;j<Surround::H;++j)
    memcpy(building->rgb+j*Surround::W,bits+j*Edge,Surround::W*sizeof(DWORD));
  }
  building->monitor=MonitorFromPoint(p,MONITOR_DEFAULTTONEAREST);
  building->space=color?color->white():0;
  building->x=x;building->y=y;building->w=w;building->h=h;building->stamp=GetTickCount64();
  EnterCriticalSection(&mutex);
  if(wantLight&&epoch==requestEpoch){swap(building,queued);lightPending=true;}
  LeaveCriticalSection(&mutex);
 }
 // A short-lived, hotspot-relative patch for the move-loop handoff. It
 // belongs to the animation thread and never aliases the worker's buffers.
 DWORD pressPixels[N*N];
 double pressUntil=0.;
 void cachePress(double time){
  if(!hadImage||!front||!front->stamp||GetTickCount64()-front->stamp>100)return;
  int left=lastX-front->x-N/2,top=lastY-front->y-N/2;
  for(int row=0;row<N;row++){
   const DWORD *src=front->rgb+max(0,min(front->h-1,top+row))*front->w;
   DWORD *dst=pressPixels+row*N;
   if(left>=0&&left+N<=front->w)memcpy(dst,src+left,N*sizeof(DWORD));
   else for(int col=0;col<N;col++)dst[col]=src[max(0,min(front->w-1,left+col))];
  }
  pressUntil=time+.065;
 }
 Tile *front,*ready,*writer;
 HANDLE stopEvent,wake,thread;
 CRITICAL_SECTION mutex;
 POINT requested,center;
 double lostAt=-1.;
 bool holdingGlass=false;
 float glassMix=1.f;
 HWND requestedWindow=NULL;
 // Only the UI thread swaps front. Hold the exact sample that produced
 // the last color, with its original screen-space hotspot, during a move.
 HWND pinnedWindow=NULL;
 double resumeUntil=0.;
 unsigned requestEpoch=0; // protected by mutex while the worker is running
 GlassImage pinnedImage(const Mask &frame)const{
  return GlassImage(front->rgb,front->w,front->h,lastX-frame.hx-front->x,lastY-frame.hy-front->y);
 }
 int extent;
 bool pending,hadImage;
 int lastX,lastY;
 double nextRequest;
 static DWORD WINAPI entry(LPVOID arg){
  static_cast<DesktopTile*>(arg)->run();
  return 0;
 }
 void run(){
  BITMAPINFO info={};
  BITMAPINFOHEADER &h=info.bmiHeader;
  h.biSize=sizeof(h);h.biWidth=Edge;h.biHeight=-Edge;
  h.biPlanes=1;h.biBitCount=32;h.biCompression=BI_RGB;
  HDC mem=CreateCompatibleDC(NULL);
  void *bits=NULL;
  HBITMAP bmp=mem?CreateDIBSection(mem,&info,DIB_RGB_COLORS,&bits,NULL,0):NULL;
  HGDIOBJ old=bmp?SelectObject(mem,bmp):NULL;
  HANDLE events[]={stopEvent,wake};
  hdr::Desktop color;
  UINT lastSpace=0;
  ULONGLONG nextLight=0;
  while(old&&bits&&WaitForMultipleObjects(2,events,FALSE,INFINITE)==WAIT_OBJECT_0+1){
   EnterCriticalSection(&mutex);
   POINT p=requested,focus=center;int size=extent;HWND moving=requestedWindow;
   unsigned epoch=requestEpoch;
   bool light=wantLight;
   LeaveCriticalSection(&mutex);
   ULONGLONG readAt=GetTickCount64();
   // Normalize the sharp patch and the environment using one output,
   // one desktop frame and the same SDR reference white. Inversion keeps
   // the original GDI path. Do not mix HDR and SDR pixels at a seam.
   bool linear=light&&color.begin(p);
   writer->monitor=light?MonitorFromPoint(p,MONITOR_DEFAULTTONEAREST):NULL;
   writer->probe=light?color.probe():hdr::Probe();
   int vx,vy,vw,vh,w,height,x,y;
   auto locate=[&](){
    vx=GetSystemMetrics(SM_XVIRTUALSCREEN);vy=GetSystemMetrics(SM_YVIRTUALSCREEN);
    vw=GetSystemMetrics(SM_CXVIRTUALSCREEN);vh=GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if(linear){
     const RECT &r=color.bounds();
     vx=r.left;vy=r.top;vw=r.right-r.left;vh=r.bottom-r.top;
    }
    w=min(size,vw);height=min(size,vh);
    x=max(vx,min(vx+vw-w,(int)focus.x-w/2));y=max(vy,min(vy+vh-height,(int)focus.y-height/2));
   };
   locate();
   if(linear)color.cachedBounds(false,p,x,y,w,height);
   writer->route=light?color.route:hdr::Standard;
   writer->white=light?color.white():0;
   writer->movingWindow=moving&&GetWindowRect(moving,&writer->windowAtCapture)?moving:NULL;
   if(linear&&(w<2||height<2||!color.read(false,x,y,w,height,writer->rgb,w,height))){
    color.finish();linear=false;locate();writer->route=hdr::Unavailable;
   }
   if(!linear){
    if(w<2||height<2)continue;
    HDC screen=GetDC(NULL);
    if(!screen)continue;
    BOOL ok=BitBlt(mem,0,0,w,height,screen,x,y,SRCCOPY|CAPTUREBLT);
    if(!ok)ok=BitBlt(mem,0,0,w,height,screen,x,y,SRCCOPY);
    BOOL flushed=GdiFlush();
    ReleaseDC(NULL,screen);
    if(!ok||!flushed)continue;
    for(int j=0;j<height;++j)
     memcpy(writer->rgb+j*w,static_cast<const DWORD*>(bits)+j*Edge,w*sizeof(DWORD));
   }
   UINT space=linear?color.white():0;
   writer->x=x;writer->y=y;writer->w=w;writer->h=height;writer->stamp=GetTickCount64();
   writer->captureMs=UINT(writer->stamp-readAt);
   EnterCriticalSection(&mutex);
   if(epoch==requestEpoch){swap(writer,ready);pending=true;}
   LeaveCriticalSection(&mutex);
   if(!light)nextLight=0;
   else if(lastSpace!=space||GetTickCount64()>=nextLight){
    nextLight=GetTickCount64()+66;
    readLight(mem,static_cast<const DWORD*>(bits),p,vx,vy,vw,vh,epoch,linear?&color:nullptr);
   }
   lastSpace=space;
   color.finish();
  }
  if(old)SelectObject(mem,old);
  if(bmp)DeleteObject(bmp);
  if(mem)DeleteDC(mem);
  return;
 }
 bool start(){
  front=&tiles[0];ready=&tiles[1];writer=&tiles[2];
  stopEvent=CreateEvent(NULL,TRUE,FALSE,NULL);
  wake=CreateEvent(NULL,FALSE,FALSE,NULL);
  if(stopEvent&&wake)thread=CreateThread(NULL,0,entry,this,0,NULL);
  if(!thread){stop();return false;}
  return true;
 }
public:
 DesktopTile():front(NULL),ready(NULL),writer(NULL),stopEvent(NULL),wake(NULL),thread(NULL),
               extent(N),pending(false),hadImage(false),lastX(0),lastY(0),nextRequest(0.){InitializeCriticalSection(&mutex);}
 ~DesktopTile(){stop();DeleteCriticalSection(&mutex);}
 void clearPress(){
  if(pressUntil>0.)SecureZeroMemory(pressPixels,sizeof(pressPixels));
  pressUntil=0.;
 }
 GlassImage pressImage(const Mask &frame,double time)const{
  if(time>=pressUntil)return GlassImage();
  return GlassImage(pressPixels,N,N,N/2-frame.hx,N/2-frame.hy);
 }
 void stop(){
  clearPress();
  if(thread){
   SetEvent(stopEvent);WaitForSingleObject(thread,INFINITE);CloseHandle(thread);
  }
  pinnedWindow=requestedWindow=NULL;resumeUntil=0.;
  if(wake)CloseHandle(wake);
  if(stopEvent)CloseHandle(stopEvent);
  if(front){SecureZeroMemory(tiles,sizeof(tiles));SecureZeroMemory(fields,sizeof(fields));}
  wantLight=lightPending=lightLive=false;
  lostAt=-1.;holdingGlass=false;glassMix=1.f;
  front=ready=writer=NULL;thread=stopEvent=wake=NULL;pending=hadImage=false;nextRequest=0.;
 }
 hdr::Route colorRoute()const{return hadImage?front->route:hdr::Standard;}
 hdr::Probe colorProbe()const{return hadImage?front->probe:hdr::Probe();}
 bool hdr10On(HMONITOR output)const{
  return output&&hadImage&&front->monitor==output&&front->probe.space==12;
 }
 bool retained()const{return holdingGlass;}
 float transmission()const{return glassMix;}
 UINT whiteLevel()const{return hadImage?front->white:0;}
 // Only queried over the left mark of the settings comparison plate.
 // The nine taps sit above the white corner and the refracted stripes.
 // Return a verdict only, never the desktop color or position.
 int referenceMatch(POINT p)const{
  if(!hadImage||holdingGlass||!front->stamp||GetTickCount64()-front->stamp>150||
     p.x!=lastX||p.y!=lastY)return 0;
  int x=lastX-front->x+5,y=lastY-front->y-12;
  if(x<1||y<1||x>=front->w-1||y>=front->h-1)return 0;
  int good=0;
  for(int j=-1;j<=1;j++)for(int i=-1;i<=1;i++)
   if(GlassReference::matches(front->rgb[(y+j)*front->w+x+i]))++good;
  return good>=7?1:2;
 }
 // Record the decision at sample selection, before the lens and cursor
 // allocation take any time. Only the UI thread reads these fields.
 int ageMs=-1;
 bool outOfBounds=false;
 int readMs()const{return front&&front->stamp?int(front->captureMs):-1;}
 bool capturedRect(HWND window,RECT &rect)const{
  if(!window||!hadImage||front->movingWindow!=window)return false;
  rect=front->windowAtCapture;
  return true;
 }
 bool pinned(HWND window)const{return window&&window==pinnedWindow;}
 bool holdingSample()const{return pinnedWindow||resumeUntil>0.;}
 void releaseMove(double time){
  if(!pinnedWindow)return;
  // Keep front readable until the first new tile arrives or the grace expires.
  pinnedWindow=NULL;resumeUntil=time+.080;nextRequest=0.;
 }
 GlassImage surroundings(const Mask &frame)const{
  if(!lightLive||!hadImage)return GlassImage();
  return GlassImage(scene->rgb,Surround::W,Surround::H,lastX-frame.hx-scene->x,lastY-frame.hy-scene->y,
                    float(Surround::W)/scene->w,float(Surround::H)/scene->h);
 }
 GlassImage image(int x,int y,const Mask &frame,double time,double hz,bool moving,bool &unchanged,HWND movingWindow=NULL,bool press=false,bool pin=false,bool light=false,V velocity=V()){
  unchanged=false;
  bool wasHeld=holdingGlass;
  holdingGlass=false;glassMix=1.f;
  ageMs=-1;outOfBounds=false;
  if(thread&&WaitForSingleObject(thread,0)==WAIT_OBJECT_0){stop();nextRequest=time+1.;}
  if(!thread&&(time<nextRequest||!start())){
   if(time>=nextRequest)nextRequest=time+1.;
   return GlassImage();
  }
  if(pinnedWindow&&(!pin||movingWindow!=pinnedWindow))releaseMove(time);
  if(pin&&movingWindow&&!resumeUntil&&hadImage&&
     (pinnedWindow||GetTickCount64()-front->stamp<=150)){
   pinnedWindow=movingWindow;
   clearPress();
   return pinnedImage(frame);
  }
  bool enteringMove=movingWindow&&movingWindow!=requestedWindow;
  HMONITOR current=light?MonitorFromPoint(POINT{x,y},MONITOR_DEFAULTTONEAREST):NULL;
  if(pressUntil>0.&&time>=pressUntil)clearPress();
  if(!resumeUntil&&(press||(enteringMove&&pressUntil<=0.)))cachePress(time);
  EnterCriticalSection(&mutex);
  // Invalidate in-flight work under the same lock as the new coordinates.
  if(resumeUntil>0.&&nextRequest==0.){++requestEpoch;pending=false;}
  bool same=hadImage&&!wasHeld&&lastX==x&&lastY==y;
  if(light&&front->stamp&&front->monitor!=current){
   front->stamp=0;scene->stamp=0;lightLive=lightPending=false;
   nextRequest=0.;same=false;hadImage=false;lostAt=-1.;
  }
  if(light&&pending&&ready->monitor!=current){pending=false;nextRequest=0.;}
  if(light!=wantLight){
   ++requestEpoch;wantLight=light;lightPending=false;scene->stamp=0;
   same=false;nextRequest=0.;
  }
  if(lightPending&&queued->monitor!=current)lightPending=false;
  if(lightPending){
   same=same&&lightLive&&queued->x==scene->x&&queued->y==scene->y&&
        queued->w==scene->w&&queued->h==scene->h&&!memcmp(queued->rgb,scene->rgb,sizeof(scene->rgb));
   swap(scene,queued);lightPending=false;
  }
  // Under load, a completed read can already be behind the pointer.
  // Keep the patch we actually displayed for the short handoff instead
  // of replacing it with the unrelated edge of a late arriving patch.
  if(pending&&(resumeUntil>0.||(light&&hadImage))&&
     (x<ready->x||y<ready->y||x>=ready->x+ready->w||y>=ready->y+ready->h)){
   pending=false;nextRequest=0.;
  }
  if(pending){
   resumeUntil=0.;
   same=same&&ready->probe.space==front->probe.space&&ready->route==front->route&&
        ready->x==front->x&&ready->y==front->y&&ready->w==front->w&&ready->h==front->h&&
        !memcmp(ready->rgb,front->rgb,ready->w*ready->h*sizeof(DWORD));
   swap(front,ready);pending=false;
  }
  // An already queued request always uses the newest physical pointer location.
  requested.x=x;requested.y=y;
  center=requested;
  if(light&&moving){
   // Only lead the capture rectangle. Keep the actual hotspot and ray
   // coordinates untouched, including on a turn or a sudden stop.
   V offset=(velocity*.012).limit(64.);
   center.x+=LONG(round(offset.x));center.y+=LONG(round(offset.y));
  }
  requestedWindow=movingWindow;
  extent=moving||movingWindow||press?Edge:N;
  LeaveCriticalSection(&mutex);
  bool outside=!front->stamp||x<front->x||y<front->y||x>=front->x+front->w||y>=front->y+front->h;
  if(resumeUntil>0.){
   if(time>=resumeUntil){resumeUntil=0.;front->stamp=0;outside=true;}
   else outside=false; // Wait for the new request instead of flooding the worker.
  }
  double period=1./max(30.,min(moving?90.:60.,hz));
  // Get a window-relative sample immediately, even if the previous idle
  // capture just finished. The UI thread still never waits on the worker.
  if(press||enteringMove||time+.00065>=nextRequest||(outside&&front->stamp)){
   if(press||enteringMove||nextRequest<=0||time-nextRequest>=period||outside)nextRequest=time;
   nextRequest+=period;
   SetEvent(wake);
  }
  if(resumeUntil>0.)return pinnedImage(frame);
  UINT space=front->route==hdr::LinearHDR?front->white:0;
  bool valid=light&&scene->stamp&&scene->monitor==current&&scene->space==space&&GetTickCount64()-scene->stamp<=300;
  if(valid!=lightLive){same=false;lightLive=valid;}
  if(front->stamp)ageMs=int(min<ULONGLONG>(2147483647,GetTickCount64()-front->stamp));
  outOfBounds=outside&&front->stamp!=0;
  bool fresh=!outside&&ageMs>=0&&ageMs<=150;
  if(fresh)lostAt=-1.;
  if(!fresh&&light&&hadImage&&ageMs>=0&&ageMs<280&&front->monitor==current){
   if(lostAt<0.)lostAt=time;
   // Retain only the local material for a short gap. Reproject an expired
   // tile at the actual position if still inside; otherwise reuse its last
   // usable hotspot while the new capture is requested at the real one.
   double fade=max((time-lostAt-.050)/.080,(ageMs-200.)/80.);
   if(fade<1.){
    glassMix=float(1.-smooth(fade));holdingGlass=true;same=false;
    if(outside){x=lastX;y=lastY;}
   }
  }
  hadImage=fresh||holdingGlass;
  if(!hadImage)return GlassImage();
  lastX=x;lastY=y;unchanged=same;
  // Reproject every animation frame, even between two completed screen reads.
  return GlassImage(front->rgb,front->w,front->h,x-frame.hx-front->x,y-frame.hy-front->y);
 }
};
