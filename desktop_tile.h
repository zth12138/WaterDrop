#pragma once
#include "liquid.h"

// Read a small part of the composited screen. Windows draws the native cursor
// separately from the screen DC, so no duplicate overlay or cursor hiding is needed.
// Only the worker touches the DC/DIB. The animation thread never waits for BitBlt.
class DesktopTile {
 enum { Edge=2*N };
 struct Tile {
  int x,y,w,h;
  ULONGLONG stamp;
  HWND movingWindow;
  RECT windowAtCapture;
  DWORD rgb[Edge*Edge];
 };
 Tile tiles[3];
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
 POINT requested;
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
  while(old&&bits&&WaitForMultipleObjects(2,events,FALSE,INFINITE)==WAIT_OBJECT_0+1){
   EnterCriticalSection(&mutex);
   POINT p=requested;int size=extent;HWND moving=requestedWindow;
   unsigned epoch=requestEpoch;
   LeaveCriticalSection(&mutex);
   int vx=GetSystemMetrics(SM_XVIRTUALSCREEN),vy=GetSystemMetrics(SM_YVIRTUALSCREEN);
   int vw=GetSystemMetrics(SM_CXVIRTUALSCREEN),vh=GetSystemMetrics(SM_CYVIRTUALSCREEN);
   int w=min(size,vw),height=min(size,vh);
   if(w<2||height<2)continue;
   int x=max(vx,min(vx+vw-w,(int)p.x-w/2));
   int y=max(vy,min(vy+vh-height,(int)p.y-height/2));
   HDC screen=GetDC(NULL);
   if(!screen)continue;
   writer->movingWindow=moving&&GetWindowRect(moving,&writer->windowAtCapture)?moving:NULL;
   BOOL ok=BitBlt(mem,0,0,w,height,screen,x,y,SRCCOPY|CAPTUREBLT);
   if(!ok)ok=BitBlt(mem,0,0,w,height,screen,x,y,SRCCOPY);
   BOOL flushed=GdiFlush();
   ReleaseDC(NULL,screen);
   if(!ok||!flushed)continue;
   for(int j=0;j<height;++j)
    memcpy(writer->rgb+j*w,static_cast<const DWORD*>(bits)+j*Edge,w*sizeof(DWORD));
   writer->x=x;writer->y=y;writer->w=w;writer->h=height;writer->stamp=GetTickCount64();
   EnterCriticalSection(&mutex);
   if(epoch==requestEpoch){swap(writer,ready);pending=true;}
   LeaveCriticalSection(&mutex);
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
  if(front)SecureZeroMemory(tiles,sizeof(tiles));
  front=ready=writer=NULL;thread=stopEvent=wake=NULL;pending=hadImage=false;nextRequest=0.;
 }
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
 GlassImage image(int x,int y,const Mask &frame,double time,double hz,bool moving,bool &unchanged,HWND movingWindow=NULL,bool press=false,bool pin=false){
  unchanged=false;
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
  if(pressUntil>0.&&time>=pressUntil)clearPress();
  if(!resumeUntil&&(press||(enteringMove&&pressUntil<=0.)))cachePress(time);
  EnterCriticalSection(&mutex);
  // Invalidate in-flight work under the same lock as the new coordinates.
  if(resumeUntil>0.&&nextRequest==0.){++requestEpoch;pending=false;}
  bool same=hadImage&&lastX==x&&lastY==y;
  if(pending&&resumeUntil>0.&&
     (x<ready->x||y<ready->y||x>=ready->x+ready->w||y>=ready->y+ready->h)){
   pending=false;nextRequest=0.;
  }
  if(pending){
   resumeUntil=0.;
   same=same&&ready->x==front->x&&ready->y==front->y&&ready->w==front->w&&ready->h==front->h&&
        !memcmp(ready->rgb,front->rgb,ready->w*ready->h*sizeof(DWORD));
   swap(front,ready);pending=false;
  }
  // An already queued request always uses the newest physical pointer location.
  requested.x=x;requested.y=y;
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
  hadImage=!outside&&GetTickCount64()-front->stamp<=150;
  if(!hadImage)return GlassImage();
  lastX=x;lastY=y;unchanged=same;
  // Reproject every animation frame, even between two completed screen reads.
  return GlassImage(front->rgb,front->w,front->h,x-frame.hx-front->x,y-frame.hy-front->y);
 }
};
