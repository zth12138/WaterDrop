#pragma once
#include "shape.h"

// Keep the physical cursor bitmap out of the system's pointer-size scaling
// path. The native CUR still defines the input position for covered roles.
class PixelCursor {
 HWND hwnd=NULL;
 HDC mem=NULL;
 HBITMAP bitmap=NULL;
 HGDIOBJ original=NULL;
 DWORD *pixels=NULL;
 bool visible=false,uploaded=false,excluded=false;
 DWORD shownRevision=0;
 POINT last={};
 HWND stillAbove=NULL;
 DWORD lastRaise=0;
 static LRESULT CALLBACK proc(HWND window,UINT msg,WPARAM w,LPARAM l){
  if(msg==WM_NCHITTEST)return HTTRANSPARENT;
  if(msg==WM_MOUSEACTIVATE)return MA_NOACTIVATE;
  if(msg==0x02E0)return 0; // WM_DPICHANGED, also compile with Win7 headers
  if(msg==WM_ERASEBKGND)return 1;
  if(msg==WM_CLOSE)return 0;
  return DefWindowProcW(window,msg,w,l);
 }
 bool open(){
  const wchar_t *cls=L"Waterdrop.PixelCursor.5";
  WNDCLASSW wc={};
  wc.hInstance=GetModuleHandleW(NULL);wc.lpszClassName=cls;wc.lpfnWndProc=proc;
  if(!RegisterClassW(&wc)&&GetLastError()!=ERROR_CLASS_ALREADY_EXISTS)return false;
  hwnd=CreateWindowExW(WS_EX_LAYERED|WS_EX_TRANSPARENT|WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW|WS_EX_TOPMOST,
        cls,L"",WS_POPUP|WS_DISABLED,0,0,N,N,NULL,NULL,wc.hInstance,NULL);
  if(!hwnd)return false;
  mem=CreateCompatibleDC(NULL);
  if(!mem)return false;
  BITMAPINFO info={};
  BITMAPINFOHEADER &bi=info.bmiHeader;
  bi.biSize=sizeof(bi);bi.biWidth=N;bi.biHeight=-N;
  bi.biPlanes=1;bi.biBitCount=32;bi.biCompression=BI_RGB;
  void *bits=NULL;
  bitmap=CreateDIBSection(mem,&info,DIB_RGB_COLORS,&bits,NULL,0);
  if(!bitmap||!bits)return false;
  pixels=static_cast<DWORD*>(bits);
  original=SelectObject(mem,bitmap);
  return original&&original!=HGDI_ERROR;
 }
 bool upload(const Mask &frame,POINT dst,DWORD rev){
  // UpdateLayeredWindow expects premultiplied BGRA, while the cursor
  // resource and preview share straight alpha. Never resample the contour.
  for(int i=0;i<N*N;i++){
   DWORD c=frame.b[i],a=c>>24;
   if(a==255||a==0){pixels[i]=a?c:0;continue;}
   DWORD r=(((c>>16)&255)*a+127)/255;
   DWORD g=(((c>>8)&255)*a+127)/255;
   DWORD b=((c&255)*a+127)/255;
   pixels[i]=(a<<24)|(r<<16)|(g<<8)|b;
  }
  POINT src={};SIZE size={N,N};
  BLENDFUNCTION blend={AC_SRC_OVER,0,255,AC_SRC_ALPHA};
  if(!UpdateLayeredWindow(hwnd,NULL,&dst,&size,mem,&src,0,&blend,ULW_ALPHA))return false;
  last=dst;shownRevision=rev;uploaded=true;
  return true;
 }
public:
 Mask anchor;
 PixelCursor(){
  anchor.clear();anchor.hx=anchor.hy=N/2;
  // An almost transparent center pixel selects the alpha cursor path.
  anchor.b[N/2*N+N/2]=0x01000000u;
 }
 bool ready()const{return hwnd&&uploaded;}
 // A copied transparent CUR and an application's own visible cursor can
 // both have unrecognized handles. Check only the cursor resource, never
 // the desktop. Two solid backgrounds also catch monochrome AND/XOR cursors.
 static bool hasVisibleImage(HCURSOR cursor){
  if(!cursor)return false;
  const int size=48,area=size*size;
  HDC dc=CreateCompatibleDC(NULL);
  if(!dc)return false;
  BITMAPINFO info={};
  BITMAPINFOHEADER &bi=info.bmiHeader;
  bi.biSize=sizeof(bi);bi.biWidth=size;bi.biHeight=-2*size;
  bi.biPlanes=1;bi.biBitCount=32;bi.biCompression=BI_RGB;
  void *bits=NULL;
  HBITMAP image=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,NULL,0);
  HGDIOBJ old=image?SelectObject(dc,image):NULL;
  int ink=0;
  if(old&&old!=HGDI_ERROR){
   DWORD *data=static_cast<DWORD*>(bits);
   fill(data,data+area,0xff000000u);
   fill(data+area,data+2*area,0xffffffffu);
   if(DrawIconEx(dc,0,0,cursor,size,size,0,NULL,DI_NORMAL)&&
      DrawIconEx(dc,0,size,cursor,size,size,0,NULL,DI_NORMAL)&&GdiFlush()){
    // Require a few pixels with at least 32 levels of contrast. Ignore
    // the anchor's single almost-transparent pixel and resampling noise.
    for(int i=0;i<area&&ink<4;i++)
     if((data[i]|~data[i+area])&0x00e0e0e0u)++ink;
   }
   SelectObject(dc,old);
  }
  if(image)DeleteObject(image);
  DeleteDC(dc);
  return ink>=4;
 }
 bool prepare(const Mask &frame,DWORD rev,bool sampling){
  if(!hwnd&&!open()){close();return false;}
  if(!uploaded&&!upload(frame,POINT{0,0},rev)){close();return false;}
  // Exclude only the cursor surface from the desktop tile used for
  // refraction/inversion. Reject unsupported modes instead of feedback.
  typedef BOOL (WINAPI *SetAffinityFn)(HWND,DWORD);
  typedef BOOL (WINAPI *GetAffinityFn)(HWND,DWORD*);
  static SetAffinityFn setAffinity=(SetAffinityFn)GetProcAddress(GetModuleHandleW(L"user32.dll"),"SetWindowDisplayAffinity");
  static GetAffinityFn getAffinity=(GetAffinityFn)GetProcAddress(GetModuleHandleW(L"user32.dll"),"GetWindowDisplayAffinity");
  if(sampling&&!excluded){
   DWORD affinity=0;
   if(!setAffinity||!getAffinity||!setAffinity(hwnd,0x11)||!getAffinity(hwnd,&affinity)||affinity!=0x11)return false;
   excluded=true;
  }
  if(!sampling&&excluded&&setAffinity&&setAffinity(hwnd,0))excluded=false;
  return true;
 }
 void hide(){
  if(visible){ShowWindow(hwnd,SW_HIDE);visible=false;}
  stillAbove=NULL;
 }
 bool hasHigherWindow()const{return stillAbove!=NULL;}
 // GW_HWNDPREV alone often points to an unrelated hidden window. Check
 // whether the root actually hit by the pointer is above this surface.
 bool below(HWND root)const{
  if(!visible||!root||root==hwnd||!IsWindowVisible(root))return false;
  HWND higher=hwnd;
  for(int i=0;i<96;i++){
   higher=GetWindow(higher,GW_HWNDPREV);
   if(!higher||higher==hwnd)return false;
   if(higher==root)return true;
  }
  return false;
 }
 bool present(const Mask &frame,DWORD rev,POINT p,bool raise=false){
  POINT dst={p.x-frame.hx,p.y-frame.hy};
  if(!uploaded||shownRevision!=rev){
   if(!upload(frame,dst,rev))return false;
  }
  // A flyout can appear after button-up without any pointer motion.
  // UpdateLayeredWindow also updates last, but never restores Z order.
  HWND above=visible?GetWindow(hwnd,GW_HWNDPREV):NULL;
  if(!above)stillAbove=NULL;
  // A system window may be in a higher band. Check every presentation,
  // but don't fight that same window on every idle/animation tick.
  bool covered=above&&(above!=stillAbove||DWORD(GetTickCount()-lastRaise)>=50);
  if(!visible||raise||covered||dst.x!=last.x||dst.y!=last.y){
   UINT flags=SWP_NOACTIVATE|SWP_NOSIZE|SWP_NOOWNERZORDER|SWP_NOSENDCHANGING;
   if(!visible)flags|=SWP_SHOWWINDOW;
   if(!SetWindowPos(hwnd,HWND_TOPMOST,dst.x,dst.y,0,0,flags))return false;
   last=dst;visible=true;
   if(covered||raise){
    lastRaise=GetTickCount();
    stillAbove=GetWindow(hwnd,GW_HWNDPREV);
   }
  }
  return true;
 }
 void close(){
  hide();
  if(hwnd)DestroyWindow(hwnd);
  if(mem&&original&&original!=HGDI_ERROR)SelectObject(mem,original);
  if(bitmap)DeleteObject(bitmap);
  if(mem)DeleteDC(mem);
  hwnd=NULL;mem=NULL;bitmap=NULL;original=NULL;pixels=NULL;
  uploaded=excluded=false;
 }
};
