#pragma once
// Win+V and the emoji picker may be non-activating XAML surfaces. Their
// bounds matter even when WindowFromPoint returns the editor underneath.
struct InputPanel {
 enum { Capacity=16 };
 struct Surface { HWND window; RECT rect; bool visible; } surfaces[Capacity]={};
 HWND hints[Capacity]={};
 unsigned pending=0;
 DWORD textPid=0,boundsRevision=0;
 RECT footprint={};
 double scanAt=0.,measureAt=0.,guardUntil=0.;
 bool chord=false,visible=false,overlap=false;
 static bool textHost(DWORD pid){
  if(!pid||pid==GetCurrentProcessId())return false;
  HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
  if(!process)return false;
  wchar_t path[MAX_PATH];DWORD size=MAX_PATH;
  BOOL ok=QueryFullProcessImageNameW(process,0,path,&size);
  CloseHandle(process);
  if(!ok)return false;
  const wchar_t *name=wcsrchr(path,L'\\');
  name=name?name+1:path;
  return !lstrcmpiW(name,L"TextInputHost.exe")||!lstrcmpiW(name,L"InputApp.exe")||
         !lstrcmpiW(name,L"WindowsInternal.ComposableShell.Experiences.TextInput.InputApp.exe");
 }
 // WinEvent callbacks run on the message thread. Defer discovery to tick.
 void notify(HWND w){
  if(!w||pending>=Capacity)return;
  for(unsigned i=0;i<pending;i++)if(hints[i]==w)return;
  hints[pending++]=w;
 }
 void consider(HWND w){
  DWORD pid=0;GetWindowThreadProcessId(w,&pid);
  if(!pid||pid==GetCurrentProcessId())return;
  if(pid!=textPid){
   if(!textHost(pid))return;
   textPid=pid;
   for(auto &s:surfaces)s=Surface();
  }
  Surface *available=NULL;
  for(auto &s:surfaces){
   if(s.window==w){measureAt=0.;return;}
   if(!s.window||(!available&&!s.visible))available=&s;
  }
  if(available){*available=Surface();available->window=w;measureAt=0.;}
 }
 void discover(){
  // CoreWindow can stay alive while DWM cloaks/uncloaks it. Also look for
  // an existing surface when starting Waterdrop with the picker open.
  const wchar_t *classes[]={L"Windows.UI.Core.CoreWindow",L"Xaml_WindowedPopupClass",
                            L"Microsoft.UI.Content.PopupWindowSiteBridge"};
  for(auto cls:classes){
   HWND w=NULL;
   for(int i=0;i<48;i++){
    w=FindWindowExW(NULL,w,cls,NULL);
    if(!w)break;
    consider(w);
   }
  }
 }
 static bool bounds(HWND w,RECT &r){
  if(!IsWindowVisible(w)||IsIconic(w)||!GetWindowRect(w,&r))return false;
  LONG width=r.right-r.left,height=r.bottom-r.top;
  if(width<100||height<100)return false;
  typedef HRESULT (WINAPI *AttrFn)(HWND,DWORD,void*,DWORD);
  static HMODULE dwm=LoadLibraryW(L"dwmapi.dll");
  static AttrFn attr=dwm?reinterpret_cast<AttrFn>(GetProcAddress(dwm,"DwmGetWindowAttribute")):NULL;
  DWORD cloaked=0;
  if(attr&&SUCCEEDED(attr(w,14,&cloaked,sizeof(cloaked)))&&cloaked)return false;
  // Ignore the full-screen transparent input host when there is no flyout.
  MONITORINFO mi={sizeof(mi)};
  if(GetMonitorInfoW(MonitorFromWindow(w,MONITOR_DEFAULTTONEAREST),&mi)&&
     width>=mi.rcWork.right-mi.rcWork.left-8&&height>=mi.rcWork.bottom-mi.rcWork.top-8)return false;
  return true;
 }
 void refresh(double t,bool down){
  // Observe only the Win+V combination, without registering or consuming
  // the system shortcut. Some builds expose no usable top-level HWND.
  bool pressed=((GetAsyncKeyState(VK_LWIN)|GetAsyncKeyState(VK_RWIN))&0x8000)&&
               (GetAsyncKeyState('V')&0x8000);
  if(pressed&&!chord){
   guardUntil=visible||guardUntil>t?0.:t+15.;
   scanAt=measureAt=0.;
  }
  chord=pressed;
  if(guardUntil>t){
   if(GetAsyncKeyState(VK_ESCAPE)&0x8000)guardUntil=0.;
   else if(down)guardUntil=min(guardUntil,t+.25);
  }
  // Keep periodic discovery out of the high-refresh movement path.
  if(t>=scanAt&&(guardUntil>t||!motion.active())){
   discover();scanAt=t+(guardUntil>t?.35:3.);
  }
  for(unsigned i=0;i<pending;i++)consider(hints[i]);
  pending=0;
  if(t<measureAt)return;
  visible=false;
  for(auto &s:surfaces){
   if(!s.window)continue;
   DWORD pid=0;GetWindowThreadProcessId(s.window,&pid);
   if(pid!=textPid){s=Surface();continue;}
   s.visible=bounds(s.window,s.rect);
   visible|=s.visible;
  }
  if(visible)guardUntil=0.;
  measureAt=t+(visible||guardUntil>t?.016:.080);
 }
 bool touches(POINT p,const Mask &frame,DWORD rev,double t){
  if(!visible){overlap=false;return guardUntil>t;}
  // Only compute alpha bounds while an input panel is present. The bitmap
  // origin moves on long strokes, so use the current physical hotspot.
  if(rev!=boundsRevision){
   int l=frame.hx,r=l,u=frame.hy,b=u;
   for(int y=0;y<N;y++)for(int x=0;x<N;x++){
    if((frame.b[y*N+x]>>24)<4)continue;
    l=min(l,x);r=max(r,x);u=min(u,y);b=max(b,y);
   }
   footprint=RECT{l-frame.hx,u-frame.hy,r+1-frame.hx,b+1-frame.hy};
   boundsRevision=rev;
  }
  RECT box=footprint,intersection;
  OffsetRect(&box,p.x,p.y);
  int margin=overlap?10:4;
  InflateRect(&box,margin,margin);
  overlap=false;
  for(const auto &s:surfaces)if(s.visible&&IntersectRect(&intersection,&box,&s.rect)){
   overlap=true;break;
  }
  return overlap;
 }
} inputPanel;
