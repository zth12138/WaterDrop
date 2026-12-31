#include "shape.h"
#include "desktop_tile.h"
#include "invert.h"
#include "pixel_cursor.h"
const wchar_t *cls=L"Waterdrop.Inverted.Cursor.1",*title=L"水滴指针";
const UINT tray=WM_APP+13;
const UINT_PTR trayRetryTimer=1;
const UINT_PTR pixelTimer=2;
const UINT_PTR releaseRaiseTimer=3;
int trayRetries=0;
HWND win;
NOTIFYICONDATAW ni={};
UINT restartMsg;
HINSTANCE app;
HCURSOR arrow;
HANDLE guardian;
bool interactive=false;
bool enabled=false,owns=false,dirty=true,trail=true,clickFX=true,hot=false,menu=false;
int strength=1,sz=0;
bool outline=false,springFX=true,dragStretch=false;
enum Material { Solid=0, Invert=1, Liquid=2 };
int material=Invert,refraction=70,blur=55;
bool staticCursor=true;
PixelCursor pixel;
bool smoothInvert=true,motionBlur=true;
bool samplesDesktop(){return material==Liquid||(material==Invert&&smoothInvert);}
// Native unsmoothed XOR must stay on the system cursor, without capturing
// the desktop. All alpha materials in B use physical-pixel composition.
bool usePixels(){return staticCursor&&(material==Solid||samplesDesktop());}
const char *formatName(){return usePixels()?"CUR_PIXEL":staticCursor?"CUR_XOR":"ANI";}
const wchar_t *formatLabel(){return usePixels()?L"B · 像素锁定":staticCursor?L"B · 原生反色":L"A · 双帧 ANI";}
DesktopTile desktop;
LiquidLens lens;
AlphaInverse alphaInverse;
double unavailableSince=0;
// Panel IDs 16 and 17 are reserved for the local circle preview.
enum SystemOption { OpenOnLaunch=18, HotkeyEnabled, AlwaysOnTop, Acrylic };
bool openOnLaunch=true,hotkeyEnabled=true,alwaysOnTop=false,acrylic=true;
int lower=1100,upper=2400,curve=1,elasticity=65;
const UINT panelGet=WM_APP+40,panelSet=WM_APP+41,openPanel=WM_APP+42;
HANDLE panelProcess=NULL;
int autoWidth=54;
double nativeScale=1.;
wchar_t settings[MAX_PATH]={};
int readSetting(const wchar_t *key,int def,int maxVal){
 unsigned int n=GetPrivateProfileInt(L"Waterdrop",key,def,settings);
 return n<=(unsigned)maxVal?(int)n:def;
}
bool saveOption(const wchar_t *key,int n){
 if(!settings[0])return false;
 wchar_t value[16];wsprintfW(value,L"%d",n);
 return WritePrivateProfileString(L"Waterdrop",key,value,settings);
}
void readSize(){
 HKEY key=NULL;
 DWORD base=48,n=sizeof(base),type=0;
 if(RegOpenKeyEx(HKEY_CURRENT_USER,L"Control Panel\\Cursors",0,KEY_QUERY_VALUE,&key)==ERROR_SUCCESS){
  if(RegQueryValueEx(key,L"CursorBaseSize",NULL,&type,(LPBYTE)&base,&n)!=ERROR_SUCCESS||type!=REG_DWORD||base>256)base=48;
  RegCloseKey(key);
 }
 HDC dc=GetDC(NULL);int dpi=dc?GetDeviceCaps(dc,LOGPIXELSX):96;
 if(dc)ReleaseDC(NULL,dc);
 typedef UINT (WINAPI *DpiFn)();
 DpiFn f=(DpiFn)GetProcAddress(GetModuleHandle(L"user32.dll"),"GetDpiForSystem");
 if(f)dpi=f();
 // Account for the user's pointer-size setting once, at render time.
 double factor=base/32.;
 nativeScale=max(1.,factor);
 autoWidth=max(24,min(72,(int)floor(base*.60*dpi/96.*factor+.5)));
}
void loadConfig(){
 readSize();
 DWORD n=GetModuleFileName(NULL,settings,MAX_PATH);
 if(!n||n>=MAX_PATH-6){settings[0]=0;return;}
 wchar_t *end=wcsrchr(settings,L'\\');
 if(!end){settings[0]=0;return;}
 lstrcpy(end+1,L"Waterdrop.ini");
 sz=readSetting(L"Size",0,5);strength=readSetting(L"Motion",1,2);
 trail=readSetting(L"Stretch",1,1)!=0;clickFX=readSetting(L"Click",1,1)!=0;
 outline=readSetting(L"Outline",0,1)!=0;
 material=readSetting(L"Material",readSetting(L"Invert",1,1),Liquid);
 staticCursor=readSetting(L"PixelCursor",1,1)!=0;
 smoothInvert=readSetting(L"SmoothInvert",1,1)!=0;
 motionBlur=readSetting(L"MotionBlur",1,1)!=0;
 refraction=readSetting(L"GlassRefraction",70,100);
 blur=readSetting(L"GlassBlur",55,100);
 springFX=readSetting(L"Bounce",1,1)!=0;
 dragStretch=readSetting(L"DragStretch",0,1)!=0;
 openOnLaunch=readSetting(L"OpenOnLaunch",1,1)!=0;
 hotkeyEnabled=readSetting(L"HotkeyEnabled",1,1)!=0;
 alwaysOnTop=readSetting(L"AlwaysOnTop",0,1)!=0;
 acrylic=readSetting(L"Acrylic",1,1)!=0;
 elasticity=max(5,readSetting(L"Elasticity",65,100));
 curve=readSetting(L"Curve",1,2);
 lower=max(200,readSetting(L"StartSpeed",strength==0?1500:strength==2?800:1100,4800));
 upper=max(lower+200,readSetting(L"FullSpeed",strength==0?3300:strength==2?1750:2400,5000));
}
int chosenWidth(){const int options[]={autoWidth,36,45,54,63,72};return options[sz];}

Motion motion;
Draw draw;
Mask lastMask;
bool isRest=false;
LARGE_INTEGER freq;
double prevTime=0,checkTime=0,lastPress=-1;
double now(){LARGE_INTEGER t;QueryPerformanceCounter(&t);return double(t.QuadPart)/freq.QuadPart;}
HMONITOR refreshMonitor=NULL;
double refreshHz=60.,refreshInterval=1./(60.*1.04);
bool updateRefresh(POINT p){
 HMONITOR monitor=MonitorFromPoint(p,MONITOR_DEFAULTTONEAREST);
 if(monitor==refreshMonitor)return false;
 refreshMonitor=monitor;
 double hz=60.;MONITORINFOEXW info={};info.cbSize=sizeof(info);
 DEVMODEW mode={};mode.dmSize=sizeof(mode);
 if(monitor&&GetMonitorInfoW(monitor,(LPMONITORINFO)&info)&&EnumDisplaySettingsW(info.szDevice,ENUM_CURRENT_SETTINGS,&mode)&&mode.dmDisplayFrequency>=30&&mode.dmDisplayFrequency<=1000)
  hz=mode.dmDisplayFrequency;
 refreshHz=hz;refreshInterval=1./max(30.,min(1000.,hz*1.04));
 return true;
}
// The shared Windows handles keep their identity when SetSystemCursor changes
// their images. Back up each distinct role; never swap the app's hit testing.
const int roleCount=12;
const WORD roleId[roleCount]={32512,32513,32642,32643,32644,32645,32646,32514,32650,32515,32631,32649};
struct Slot{
 HCURSOR handle,original;
 bool installed,anchor,dragFrame;
 DWORD hx,hy,revision;
};
Slot slots[roleCount]={};
DWORD revision=0;
#include "input_panel.h"
#include "diagnostics.h"
// A regular topmost window cannot reliably cover the shell's flyout
// surfaces. Hand just the current shared role to the Windows cursor plane.
// Never change the user's PixelCursor setting or reopen the layered window.
struct PanelRoute {
 HWND root=NULL;
 int role=-1;
 bool shell=false,blocked=false,excluded=false,candidate=false;
 bool fromInput=false,fromBounds=false;
 double nextCheck=0.;
 static bool shellHost(HWND w){
  DWORD pid=0;
  GetWindowThreadProcessId(w,&pid);
  if(!pid||pid==GetCurrentProcessId())return false;
  HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
  if(!process)return false;
  wchar_t path[MAX_PATH];DWORD size=MAX_PATH;
  BOOL ok=QueryFullProcessImageNameW(process,0,path,&size);
  CloseHandle(process);
  if(!ok)return false;
  const wchar_t *name=wcsrchr(path,L'\\');
  name=name?name+1:path;
  return !lstrcmpiW(name,L"ShellExperienceHost.exe")||!lstrcmpiW(name,L"ShellHost.exe")||
         !lstrcmpiW(name,L"TextInputHost.exe")||!lstrcmpiW(name,L"InputApp.exe")||
         !lstrcmpiW(name,L"StartMenuExperienceHost.exe")||!lstrcmpiW(name,L"ActionCenter.exe");
 }
 void select(HWND under,int actual,double t,bool input=false){
  if(!usePixels()||!under)under=NULL;
  if(under!=root){
   root=under;shell=blocked=excluded=candidate=false;nextCheck=0.;
   if(root){
    wchar_t cls[96]={};GetClassNameW(root,cls,96);
    // Keep the taskbar/notification area on the transparent-copy path.
    excluded=!lstrcmpiW(cls,L"Shell_TrayWnd")||!lstrcmpiW(cls,L"Shell_SecondaryTrayWnd")||
             !lstrcmpiW(cls,L"NotifyIconOverflowWindow")||!lstrcmpiW(cls,L"TopLevelWindowForOverflowXamlIsland")||
             !lstrcmpiW(cls,L"Progman")||!lstrcmpiW(cls,L"WorkerW");
    if(!excluded)shell=!lstrcmpiW(cls,L"ControlCenterWindow")||
                       !lstrcmpiW(cls,L"XamlExplorerHostIslandWindow")||shellHost(root);
   }
  }
  // Other Windows builds use different hosts. Confirm the same hit window
  // remains above us across two presentations before handing off. Latch
  // until the pointer leaves so hiding the layer cannot undo the decision.
  if(root&&!excluded&&!shell&&!blocked&&actual>=0&&t>=nextCheck){
   bool higher=pixel.below(root);
   blocked=higher&&candidate;
   candidate=higher;
   nextCheck=t+(higher?.012:.080);
  }
  // Win+V can be drawn above the hit-test window. Keep the arrow slot
  // prepared even if the shell temporarily supplies a private cursor copy.
  int next=input?max(0,actual):(root&&(shell||blocked)&&actual>=0?actual:-1);
  bool byBounds=input&&inputPanel.overlap;
  if(next!=role||fromInput!=input||fromBounds!=byBounds)
   trace.line("PANEL_NATIVE active=%d role=%d shell=%d above=%d input=%d bounds=%d",
              int(next>=0),next,int(shell),int(blocked),int(input),int(byBounds));
  fromInput=input;fromBounds=byBounds;
  role=next;
 }
 bool anchorFor(int i)const{return usePixels()&&i!=role;}
} panelRoute;
bool matches(int i,bool exact){
 ICONINFO info={};
 if(!GetIconInfo(LoadCursor(NULL,MAKEINTRESOURCE(roleId[i])),&info))return false;
 BITMAP bm={};GetObject(info.hbmMask,sizeof(bm),&bm);
 DeleteObject(info.hbmMask);if(info.hbmColor)DeleteObject(info.hbmColor);
 return info.hbmColor && bm.bmWidth==N && bm.bmHeight==N &&
    info.xHotspot>5 && info.yHotspot>5 && info.xHotspot<N-5 && info.yHotspot<N-5 &&
    (!exact||(info.xHotspot==slots[i].hx&&info.yHotspot==slots[i].hy));
}
bool ours(){return matches(0,owns);}
bool restoreRole(int i,HCURSOR original,bool exact){
 if(!matches(i,exact))return true;
 HCURSOR cp=CopyIcon(original);
 if(cp){
  double begin=trace.active?now():0.;
  BOOL ok=SetSystemCursor(cp,roleId[i]);
  if(trace.active)trace.publish(i,begin,ok,ok?0:GetLastError(),true);
  if(ok)return true;
 }
 if(cp)DestroyCursor(cp);
 return false;
}
bool releaseRole(int i){
 Slot &r=slots[i];
 if(!r.installed)return true;
 if(!restoreRole(i,r.original,true))return false;
 r.installed=false;r.revision=0;
 return true;
}
void releaseAll(){
 bool ok=true;
 for(int i=roleCount-1;i>=0;--i)if(!releaseRole(i))ok=false;
 if(!ok)SystemParametersInfoW(SPI_SETCURSORS,0,NULL,0);
 for(auto &r:slots){
  if(r.original)DestroyCursor(r.original);
  r=Slot();
 }
 owns=false;
}
int guard(DWORD pid){
 HANDLE parent=OpenProcess(SYNCHRONIZE,FALSE,pid);
 if(!parent)return 2;
 wchar_t name[80];wsprintfW(name,L"Local\\Waterdrop.Ready.%lu",pid);
 HANDLE ready=OpenEvent(EVENT_MODIFY_STATE,FALSE,name);
 HCURSOR old[roleCount]={};
 if(!ready)return 3;
 for(int i=0;i<roleCount;i++){
  HCURSOR h=LoadCursor(NULL,MAKEINTRESOURCE(roleId[i]));
  if(!h&&(i==10||i==11))continue;
  old[i]=h?CopyIcon(h):NULL;
  if(!old[i]){for(int j=0;j<i;j++)if(old[j])DestroyCursor(old[j]);CloseHandle(ready);CloseHandle(parent);return 3;}
 }
 SetEvent(ready);CloseHandle(ready);
 WaitForSingleObject(parent,INFINITE);
 bool ok=true;
 for(int i=roleCount-1;i>=0;--i){
  if(old[i]){if(!restoreRole(i,old[i],false))ok=false;DestroyCursor(old[i]);}
 }
 if(!ok)SystemParametersInfoW(SPI_SETCURSORS,0,NULL,0);
 CloseHandle(parent);return 0;
}
bool startGuard(){
 wchar_t name[80],exe[MAX_PATH],cmd[MAX_PATH+100];
 DWORD n=GetModuleFileName(NULL,exe,MAX_PATH);if(!n||n>=MAX_PATH-1)return false;
 wsprintfW(name,L"Local\\Waterdrop.Ready.%lu",GetCurrentProcessId());
 HANDLE ready=CreateEvent(NULL,TRUE,FALSE,name);if(!ready)return false;
 wsprintfW(cmd,L"\"%s\" /guard %lu",exe,GetCurrentProcessId());
 STARTUPINFOW si={};si.cb=sizeof(si);PROCESS_INFORMATION pi={};
 bool ok=CreateProcess(exe,cmd,NULL,NULL,FALSE,0,NULL,NULL,&si,&pi)!=0;
 if(ok){
  CloseHandle(pi.hThread);guardian=pi.hProcess;
  HANDLE waits[]={ready,guardian};
  ok=WaitForMultipleObjects(2,waits,FALSE,3000)==WAIT_OBJECT_0;
 }
 CloseHandle(ready);return ok;
}
void tooltip(){
 if(!trace.good())lstrcpy(ni.szTip,L"水滴指针  ·  诊断日志不可用");
 else if(!enabled)lstrcpy(ni.szTip,L"水滴指针  ·  诊断已暂停");
 else wsprintfW(ni.szTip,L"水滴指针  ·  %s  ·  已标记 %u 次  ·  %s",formatLabel(),trace.markers,
                trace.hotkey?L"Ctrl + Alt + F10 标记":L"右键标记");
 Shell_NotifyIcon(NIM_MODIFY,&ni);
}
// A and the temporary system-panel cursor use two identical ANI frames.
// B normally feeds a single RT_CURSOR (two hotspot WORDs plus the DIB).
// Both routes share the bottom-up pixels, AND mask and physical dimensions.
struct NativeCursor {
 enum { dibBytes=40+N*N*4+BYTES, iconBytes=22+dibBytes,
        frameBytes=8+iconBytes, total=12+44+12+2*frameBytes };
 alignas(4) BYTE data[total];int pos;
 void put16(unsigned n){data[pos++]=(BYTE)n;data[pos++]=(BYTE)(n>>8);}
 void put32(unsigned n){put16(n);put16(n>>16);}
 void tag(const char *s){memcpy(data+pos,s,4);pos+=4;}
 NativeCursor(){
  pos=0;
  tag("RIFF");put32(total-8);tag("ACON");
  tag("anih");put32(36);put32(36);put32(2);put32(2);
  put32(0);put32(0);put32(0);put32(0);put32(600);put32(1);
  tag("LIST");put32(4+2*frameBytes);tag("fram");
 }
 HCURSOR make(const Mask &m,bool single){
  // Keep the 68-byte RIFF prefix untouched even across repeated A/B changes.
  pos=68;
  if(single){
   put16(m.hx);put16(m.hy);
  }else{
   tag("icon");put32(iconBytes);
   put16(0);put16(2);put16(1);
   put16(N*257);put16(0);put16(m.hx);put16(m.hy);put32(dibBytes);put32(22);
  }
  put32(40);put32(N);put32(N*2);put16(1);put16(32);
  put32(BI_RGB);put32(N*N*4+BYTES);put32(0);put32(0);put32(0);put32(0);
  for(int y=N-1;y>=0;y--){memcpy(data+pos,m.b+N*y,N*4);pos+=N*4;}
  for(int y=N-1;y>=0;y--){memcpy(data+pos,m.a+STR*y,STR);pos+=STR;}
  if(single){
   if(pos!=68+4+dibBytes)return NULL;
   return (HCURSOR)CreateIconFromResourceEx(data+68,4+dibBytes,FALSE,0x30000,N,N,0);
  }
  if(pos+frameBytes!=total)return NULL;
  memcpy(data+pos,data+68,frameBytes);
  return (HCURSOR)CreateIconFromResourceEx(data,total,FALSE,0x30000,N,N,0);
 }
};
NativeCursor native;
HCURSOR toNative(const Mask &frame,bool panel=false){return native.make(frame,staticCursor&&!panel);}

struct Passage{
 double lastMove=-1,busySince=-1,hungSince=-1,visualSince=0,transitionAt=0,transitionDuration=.14,fromPhase=0;
 HWND hungWindow=NULL;
 int role=-1,visual=VIS_NORMAL,visualRole=-1,fromVisual=VIS_NORMAL,fromRole=-1;
 bool customSource=false;
 V fromPoints[Draw::P];
 bool moving(double t)const{return lastMove>=0&&t-lastMove<.100;}
 double blend(double t)const{return smooth((t-transitionAt)/max(.001,transitionDuration));}
 bool transition(double t)const{return t-transitionAt<transitionDuration;}
 bool needsFrame(double t)const{
  if(visual==VIS_BUSY||visual==VIS_UNRESPONSIVE||transition(t))return true;
  return (visual==VIS_RESIZE&&t-visualSince<.24)||(visual==VIS_PRECISION&&visualRole==1&&t-visualSince<.22);
 }
 void select(int next,int nextRole,double t){
  if(visualRole<0){
   role=nextRole;visualRole=0;visual=VIS_NORMAL;visualSince=transitionAt=t;
   if(next==VIS_NORMAL){visualRole=nextRole;transitionAt=t-.15;return;}
   fromVisual=VIS_NORMAL;fromRole=0;visual=next;visualRole=nextRole;visualSince=transitionAt=t;
   transitionDuration=next==VIS_UNRESPONSIVE?.18:next==VIS_BUSY?.14:next==VIS_RESIZE?.11:.12;return;
  }
  bool changed=next!=visual||((next==VIS_RESIZE||next==VIS_PRECISION)&&nextRole!=visualRole);
  role=nextRole;
  if(!changed){visualRole=nextRole;return;}
  customSource=transition(t);
  if(customSource)for(int i=0;i<Draw::P;i++)fromPoints[i]=draw.points[i];
  fromVisual=visual;fromRole=visualRole;fromPhase=max(0.,t-visualSince);
  visual=next;visualRole=nextRole;visualSince=transitionAt=t;
  transitionDuration=next==VIS_UNRESPONSIVE?.18:next==VIS_BUSY?.14:next==VIS_RESIZE?.11:next==VIS_PRECISION?.12:.15;
 }
} pass;
// Keep one gesture across the short gap between the non-client press
// and the system move loop. Never take ownership of an application's cursor.
struct DragStart {
 HWND window=NULL;
 double pressedAt=-1,missingAt=-1;
 bool fromArrow=false,prime=false;
 void observe(int current,bool down,double t){
  if(current>=0)missingAt=-1;
  else if(missingAt<0)missingAt=t;
  if(!down){
   window=NULL;pressedAt=-1;fromArrow=prime=false;
   return;
  }
  if(pressedAt<0){
   pressedAt=t;fromArrow=pass.role==0||(pass.role<0&&current==0);
   prime=true;
  }
  GUITHREADINFO gui={sizeof(gui)};
  window=GetGUIThreadInfo(0,&gui)&&(gui.flags&GUI_INMOVESIZE)?gui.hwndMoveSize:NULL;
 }
 bool starting(double t)const{return pressedAt>=0&&t-pressedAt<.090;}
 bool keepArrow(double t)const{return fromArrow&&(starting(t)||window);}
 bool waitForRole(double t)const{
  double grace=(window||starting(t))?.095:.035;
  return missingAt>=0&&t-missingAt<grace;
 }
} dragStart;
// A: use native single-image cursors during a window move. A static ANI
// still has a Windows playback clock even if both images are identical.
struct NativeMove {
 bool active=false,latched=false,pressed=false,waiting=false;
 POINT pressPoint={};
 HWND probed=NULL;
 POINT point={};
 double probedAt=-1.;
 bool onCaption=false;
 bool caption(HWND root,POINT p,double t,bool force){
  if(!root)return false;
  bool same=probed==root&&point.x==p.x&&point.y==p.y;
  // A stationary pointer can outlive a tab layout change. Recheck rarely
  // at rest, and never issue cross-thread probes at mouse report rate.
  if(same&&t-probedAt<(force?.080:.200))return onCaption;
  if(!force&&root==probed&&t-probedAt<.016)return onCaption;
  DWORD_PTR hit=0;
  bool known=SendMessageTimeoutW(root,WM_NCHITTEST,0,MAKELPARAM(p.x,p.y),
               SMTO_ABORTIFHUNG|SMTO_BLOCK,force?4:2,&hit)!=0;
  if(!known&&!same)onCaption=false;
  if(known)onCaption=hit==HTCAPTION;
  probed=root;point=p;probedAt=t;
  return onCaption;
 }
 void observe(const CURSORINFO &ci,int role,bool down,HWND root,double t,double dt){
  bool was=active;
  bool eligible=!staticCursor&&ci.flags==CURSOR_SHOWING;
  bool first=eligible&&down&&!pressed,released=pressed&&!down;
  pressed=eligible&&down;
  if(!eligible){
   latched=active=waiting=onCaption=false;probed=NULL;
  }else if(!down){
   latched=waiting=false;
   // Install the same steady frame while approaching a draggable caption.
   // Don't disturb a fast pass, link/text transition or ordinary click.
   V delta=V(ci.ptScreenPos.x,ci.ptScreenPos.y)-motion.prev;
   double speed=motion.started?delta.mag()/max(.001,dt):0.;
   bool settled=motion.pose.amount<.04&&motion.age>=.25&&abs(motion.squash)<.004;
   bool slow=was?(speed<620.||delta.mag()<=2.):speed<360.;
   bool hover=role==0&&pass.visual==VIS_NORMAL&&!pass.transition(t)&&settled&&slow;
   active=hover&&caption(root,ci.ptScreenPos,t,released);
  }else{
   if(first){
    // A button beside a draggable caption must keep its own click feedback.
    latched=(role==0&&caption(root,ci.ptScreenPos,t,true))||
            (was&&role==6&&dragStart.fromArrow);
    pressPoint=ci.ptScreenPos;
    // On a fast click without a hover frame, leave the existing ANI alone
    // until the pointer actually starts to travel or the move loop starts.
    waiting=latched&&!was;
   }
   if(!latched&&dragStart.window&&dragStart.fromArrow)latched=true;
   if(dragStart.window||role!=0||ci.ptScreenPos.x!=pressPoint.x||ci.ptScreenPos.y!=pressPoint.y)
    waiting=false;
   active=latched&&!waiting&&(role==0||role==6);
   if(first&&latched)
    trace.line("A_PRESS prepared=%d source=%s",int(was&&slots[0].dragFrame&&slots[6].dragFrame),
               dragStart.window?"move":"caption");
  }
  if(active!=was){
   dirty=true;
   trace.line("A_MOVE active=%d source=%s role=%d scale=%.3f stretchHeld=%d",
              int(active),!active?"exit":!down?"hover":dragStart.window?"move":"caption",
              role,nativeScale,int(dragStretch));
  }
 }
 bool single(int i)const{return active&&(i==0||i==6);}
 bool steady()const{return waiting||(active&&(!pressed||!(trail&&dragStretch)));}
} nativeMove;
bool busyFrame(){
 return draw.exposure.active()||(trail&&motion.stretching())||(clickFX&&motion.age<.24)||
        (springFX&&(motion.squash!=0||motion.rate!=0))||pass.visual!=VIS_NORMAL||pass.transition(now());
}
bool installFrame(int i,const Mask &frame){
 Slot &r=slots[i];
 if(r.installed&&!matches(i,true)){trace.line("SLOT_MISMATCH role=%d",i);return false;}
 bool single=nativeMove.single(i);
 HCURSOR cursor=single?native.make(frame,true):toNative(frame,usePixels()&&i==panelRoute.role);
 if(!cursor){trace.line("CREATE_FAIL format=%s role=%d error=%lu",formatName(),i,GetLastError());return false;}
 double begin=now();
 BOOL ok=SetSystemCursor(cursor,roleId[i]);
 trace.publish(i,begin,ok,ok?0:GetLastError(),false,single);
 if(!ok){DestroyCursor(cursor);return false;}
 r.installed=true;r.anchor=panelRoute.anchorFor(i);r.dragFrame=single;
 r.hx=frame.hx;r.hy=frame.hy;r.revision=revision;
 return true;
}
bool paint(){
 if(!motion.started)draw.exposure.reset();
 bool fixedMove=nativeMove.steady()&&pass.visual==VIS_NORMAL;
 bool resting=fixedMove||!busyFrame();
 bool glass=material==Liquid;
 if(!samplesDesktop()&&owns&&!dirty&&isRest&&resting)return true;
 isRest=resting;
 static Mask frame;
 // Smooth inversion and glass both start with a neutral coverage mask.
 draw.rawMask=samplesDesktop();draw.keyline=outline&&!draw.rawMask;draw.invert=material!=Solid;draw.bounce=springFX?elasticity:0;
 double t=now(),mix=pass.blend(t);
 // Windows applies the accessibility cursor multiplier to single-image
 // CURs. Rasterize at the compensated width, retaining the true hotspot.
 double width=nativeMove.active?chosenWidth()/nativeScale:chosenWidth();
 if(fixedMove){
  Motion rest;
  draw.render(rest,frame,width,false,false);
 }
 else if(nativeMove.active||mix>=.999)draw.render(motion,frame,width,trail,clickFX,pass.visual,pass.visualRole,max(0.,t-pass.visualSince),motion.held);
 else draw.renderMorph(motion,frame,chosenWidth(),trail,clickFX,
  pass.fromVisual,pass.fromRole,pass.fromPhase+max(0.,t-pass.transitionAt),
  pass.visual,pass.visualRole,max(0.,t-pass.visualSince),motion.held,mix,
  pass.customSource?pass.fromPoints:NULL);
 if(samplesDesktop()){
  GlassImage background;
  static bool previousLive=false;
  bool unchanged=false;
  HWND moving=!glass&&motion.held?dragStart.window:NULL;
  if(motion.started){
   background=desktop.image((int)motion.prev.x,(int)motion.prev.y,frame,t,refreshHz,
                            pass.moving(t)||motion.speed>2.||motion.pose.amount>.01,unchanged,moving,
                            !glass&&dragStart.prime);
   dragStart.prime=false;
  }
  if(!motion.started||background.pixels)unavailableSince=0;
  else if(!unavailableSince)unavailableSince=t;
  bool cacheUsed=false,alignedWindow=false;
  if(glass){
   bool reuse=previousLive&&unchanged;
   previousLive=background.pixels!=NULL;
   if(reuse&&owns&&!dirty&&lens.lastWidth==width&&lens.lastOutline==outline&&
      frame.same(lens.geometry))return true;
   lens.apply(draw,frame,width,outline,background,refraction,blur);
  }else{
   previousLive=false;
   DragOffset drag;
   RECT before,after;
   bool aligned=moving&&desktop.capturedRect(moving,before)&&GetWindowRect(moving,&after);
   alignedWindow=aligned;
   // Reuse only the background, never the rendered frame. The click spring
   // and the ripple keep advancing while the first move sample is pending.
   if(!motion.held||aligned)desktop.clearPress();
   if(aligned){
    drag.track(before,after,(int)motion.prev.x-frame.hx,(int)motion.prev.y-frame.hy);
   }else if(motion.held&&(moving||!background.pixels)){
    GlassImage prior=desktop.pressImage(frame,t);
    if(prior.pixels){background=prior;cacheUsed=true;}
   }
   alphaInverse.apply(draw,frame,outline,background,(drag.dx||drag.dy)?&drag:NULL);
  }
  int source=cacheUsed?3:alignedWindow?2:background.pixels?1:0;
  if(source!=trace.lastSource){
   trace.line("BACKGROUND source=%s",cacheUsed?"press-cache":alignedWindow?"window":background.pixels?"desktop":"fallback");
   trace.lastSource=source;
  }
 }
 if(owns&&frame.same(lastMask))return true;
 ++revision;
 trace.frame(frame);
 lastMask=frame;return true;
}
int identify(HCURSOR h){
 if(!h)return -1;
 for(int i=0;i<roleCount;i++)if(h==slots[i].handle)return i;
 return -1;
}
// Only Windows visibility flags can end a gesture. A different handle may
// simply be a copy of the transparent anchor held by a shell control.
int displayRole(const CURSORINFO &ci){
 return ci.flags==CURSOR_SHOWING?max(0,identify(ci.hCursor)):-1;
}
bool staleRole(int i){
 const Slot &r=slots[i];
 return r.handle&&r.original&&(!r.installed||r.anchor!=panelRoute.anchorFor(i)||
        r.dragFrame!=nativeMove.single(i)||(!r.anchor&&r.revision!=revision));
}
bool syncRole(int i){
 if(!staleRole(i))return true;
 Slot &r=slots[i];
 if(installFrame(i,panelRoute.anchorFor(i)?pixel.anchor:lastMask))return true;
 // Some Windows versions expose a PEN or HAND handle but do not accept
 // SetSystemCursor for that ID. Never drop a role we already own.
 if(!r.installed&&(i==10||i==11)){
  r.handle=NULL;
  return true;
 }
 return false;
}
// Windows can select any shared role before the next poll. Keep a custom
// image in every supported slot for the entire enabled session. A bridge
// is the last rendered pose, so the first morph frame continues that pose.
struct RoleBridges {
 int next=1;
 double due=0;
 bool pending=false,reset=false;
} bridges;
struct CursorImageCache {
 HCURSOR handle=NULL;
 bool checked=false,nativeImage=false;
 bool useNative(HCURSOR h){
  if(!checked||h!=handle){
   handle=h;checked=true;
   nativeImage=PixelCursor::hasVisibleImage(h);
   trace.line("PIXEL_OTHER image=%s display=%s",nativeImage?"visible":"empty_or_unreadable",
              nativeImage?"native":"waterdrop");
  }
  return nativeImage;
 }
} cursorImage;
// Use one visibility decision for animation, idle polls, raw input, and
// modal menus. Re-read the handle and position together just before display.
bool followPixels(bool raise=false){
 if(!enabled||!pixel.ready()||!usePixels())return true;
 CURSORINFO ci={sizeof(ci)};
 if(!GetCursorInfo(&ci))return true;
 if(ci.flags!=CURSOR_SHOWING){
  cursorImage.checked=false;pixel.hide();return true;
 }
 int current=identify(ci.hCursor);
 if(current<0){
  // Yield only to a positively identified visible native image. Keep
  // motion and passage alive even while that application draws its cursor.
  if(cursorImage.useNative(ci.hCursor)){pixel.hide();return true;}
  current=0;
 }else{
  cursorImage.checked=false;
  // Keep the overlay until the visible native frame has been installed.
  if(slots[current].installed&&!slots[current].anchor){
   pixel.hide();return true;
  }
 }
 if(!slots[current].installed)return true;
 POINT p=ci.ptScreenPos;
 if(material==Solid&&motionBlur)draw.exposure.sample(V(p.x,p.y));
 bool higher=pixel.hasHigherWindow();
 if(!pixel.present(lastMask,revision,p,raise)){
  trace.line("PIXEL_PRESENT_FAILED error=%lu",GetLastError());
  return false;
 }
 if(higher!=pixel.hasHigherWindow())
  trace.line("PIXEL_ORDER higherWindow=%d",int(pixel.hasHigherWindow()));
 return true;
}
bool syncRoles(double t,int current,bool preload=false){
 if(usePixels()&&(!pixel.ready()||preload||bridges.reset)){
  if(!pixel.prepare(lastMask,revision,samplesDesktop())){
   trace.line("PIXEL_PREPARE_FAILED error=%lu sampled=%d",GetLastError(),int(samplesDesktop()));
   if(preload)return false;
   // Material change on a system without capture exclusion. Do not let
   // the screen reader feed the pointer back into its own next frame.
   staticCursor=false;preload=true;++revision;
   trace.line("PIXEL_FALLBACK format=ANI");tooltip();
  }
 }
 if(usePixels()){
  // On exit, show the matching layer before replacing the visible system
  // image with its transparent anchor. On entry, install first, then hide.
  if(current>=0&&slots[current].installed&&!slots[current].anchor&&
     panelRoute.anchorFor(current)&&!preload&&!bridges.reset){
   CURSORINFO ci={sizeof(ci)};
   if(GetCursorInfo(&ci)&&ci.flags==CURSOR_SHOWING&&identify(ci.hCursor)==current&&
      !pixel.present(lastMask,revision,ci.ptScreenPos,true))return false;
  }
  if(current>=0&&!syncRole(current))return false;
  if(!followPixels(preload||bridges.reset))return false;
  for(int i=0;i<roleCount;i++)if(!syncRole(i))return false;
  bridges=RoleBridges();owns=true;
  return true;
 }
 if(pixel.ready()){
  // Change material or leave B without keeping a second visible image.
  preload=true;
 }
 // Only the visible role and the arrow track every changed animation frame.
 if(current>0&&!syncRole(current))return false;
 if(!syncRole(0))return false;
 owns=true;
 if(nativeMove.active&&!preload){
  // Never send the scale-compensated cursor to the other ten roles.
  bridges=RoleBridges();
  return syncRole(6);
 }
 if(preload||bridges.reset){
  bridges=RoleBridges();
  for(int i=1;i<roleCount;i++)if(!syncRole(i))return false;
  pixel.close();
  return true;
 }
 // Restore SIZEALL before the ordinary background bridge rotation.
 if(slots[6].dragFrame&&!syncRole(6))return false;
 // Preserve the title-bar handoff, even if another role is next in line.
 if(current==0&&dragStart.fromArrow&&dragStart.starting(t)&&!syncRole(6))return false;
 // A background sample can change every tick. Rotate through at most two
 // inactive slots per batch, always publishing the newest available frame.
 // Do not leave transient click rings or stretched tails in idle slots.
 bridges.pending=false;
 int budget=t>=bridges.due?2:0;
 if(budget){
  for(int n=0;n<roleCount-1&&budget>0;n++){
   int i=bridges.next;
   if(++bridges.next==roleCount)bridges.next=1;
   if(!staleRole(i))continue;
   if(!syncRole(i))return false;
   --budget;
  }
  if(budget<2)bridges.due=t+.012;
 }
 for(int i=1;i<roleCount;i++)if(staleRole(i)){bridges.pending=true;break;}
 return true;
}
bool isResizeRole(int i){return i>=2&&i<=6;}
bool isBusyRole(int i){return i==7||i==8;}
HWND rootWindowAt(POINT p){
 HWND w=WindowFromPoint(p);if(!w)return NULL;
 HWND root=GetAncestor(w,GA_ROOT);return root?root:w;
}
bool windowHung(HWND w){
 if(!w)return false;
 wchar_t className[64]={};
 if(GetClassNameW(w,className,64)>0&&lstrcmpiW(className,L"Ghost")==0)return true;
 typedef BOOL (WINAPI *HungFn)(HWND);
 static HungFn fn=(HungFn)GetProcAddress(GetModuleHandleW(L"user32.dll"),"IsHungAppWindow");
 return fn&&fn(w)!=FALSE;
}
void updateVisual(int current,HWND under,double t){
 int target=VIS_NORMAL;
 if(windowHung(under)){
  if(pass.hungWindow!=under){pass.hungWindow=under;pass.hungSince=t;}
  if(pass.hungSince>=0&&t-pass.hungSince>=.62)target=VIS_UNRESPONSIVE;
 }else{pass.hungWindow=NULL;pass.hungSince=-1;}
 if(target==VIS_NORMAL&&isBusyRole(current)){
  if(pass.busySince<0)pass.busySince=t;
  if(t-pass.busySince>=.18)target=VIS_BUSY;
 }else pass.busySince=-1;
 if(target==VIS_NORMAL){
  if(current==11)target=VIS_LINK;
  else if(current==1||current==9||current==10)target=VIS_PRECISION;
  else if(isResizeRole(current)&&!(current==6&&(nativeMove.active||dragStart.keepArrow(t))))target=VIS_RESIZE;
 }
 pass.select(target,current,t);
}
void pauseFX(){
 nativeMove=NativeMove();
 KillTimer(win,pixelTimer);
 KillTimer(win,releaseRaiseTimer);
 panelRoute=PanelRoute();
 inputPanel=InputPanel();
 cursorImage.checked=false;
 releaseAll();
 pixel.close();
 trace.pause();
 desktop.stop();unavailableSince=0;
 isRest=false;pass=Passage();dragStart=DragStart();bridges=RoleBridges();
 enabled=false;motion=Motion();tooltip();
}
// Force a new publication even if the stationary cursor is byte-for-byte
// unchanged. A/B switches must also replace every preloaded bridge.
bool publishFormat(const char *reason){
 bool wasMoving=nativeMove.active;
 nativeMove=NativeMove();
 if(wasMoving){
  dirty=true;draw.exposure.reset();
  if(!paint())return false;
 }
 panelRoute=PanelRoute();
 inputPanel=InputPanel();
 cursorImage.checked=false;
 const Mask &resource=usePixels()?pixel.anchor:lastMask;
 trace.line("FORMAT_BEGIN reason=%s format=%s width=%d hx=%d hy=%d",reason,formatName(),N,resource.hx,resource.hy);
 HCURSOR test=toNative(resource);
 ICONINFO info={};BITMAP bitmap={};
 bool read=test&&GetIconInfo(test,&info);
 if(read&&info.hbmMask)GetObject(info.hbmMask,sizeof(bitmap),&bitmap);
 bool valid=read&&info.hbmColor&&bitmap.bmWidth==N&&bitmap.bmHeight==N&&
            info.xHotspot==DWORD(resource.hx)&&info.yHotspot==DWORD(resource.hy);
 trace.line("RESOURCE format=%s size=%ldx%ld hx=%lu hy=%lu valid=%d",formatName(),
            bitmap.bmWidth,bitmap.bmHeight,info.xHotspot,info.yHotspot,int(valid));
 if(info.hbmMask)DeleteObject(info.hbmMask);
 if(info.hbmColor)DeleteObject(info.hbmColor);
 if(test)DestroyCursor(test);
 if(!valid)return false;
 CURSORINFO ci={sizeof(ci)};
 int current=GetCursorInfo(&ci)?displayRole(ci):0;
 ++revision;
 if(!syncRoles(now(),current,true))return false;
 int installed=0;
 for(int i=0;i<roleCount;i++)if(slots[i].installed){
  if(!matches(i,true)){trace.line("FORMAT_MISMATCH role=%d format=%s",i,formatName());return false;}
  ++installed;
 }
 trace.line("FORMAT_READY reason=%s format=%s rev=%lu installed=%d visibleWidth=%d",reason,formatName(),revision,installed,chosenWidth());
 trace.config();trace.flushSoon();
 return true;
}
bool switchFormat(bool useStatic){
 if(staticCursor==useStatic)return true;
 if(!enabled)return false;
 bool previous=staticCursor;
 if(samplesDesktop())desktop.stop();
 staticCursor=useStatic;
 if(!publishFormat("switch")){
  trace.line("FORMAT_FAILED format=%s",formatName());
  staticCursor=previous;
  if(!publishFormat("rollback"))pauseFX();
  tooltip();return false;
 }
 if(!saveOption(L"PixelCursor",staticCursor))trace.line("FORMAT_SAVE_FAILED format=%s",formatName());
 tooltip();return true;
}
bool resumeFX(){
 if(!guardian||WaitForSingleObject(guardian,0)!=WAIT_TIMEOUT)return false;
 for(int i=0;i<roleCount;i++){
  Slot &r=slots[i];r.handle=LoadCursor(NULL,MAKEINTRESOURCE(roleId[i]));
  if(!r.handle&&(i==10||i==11))continue;
  if(!r.handle||!(r.original=CopyIcon(r.handle))){releaseAll();return false;}
 }
 arrow=slots[0].handle;
 trace.resume();
 owns=false;enabled=true;motion=Motion();pass=Passage();
 prevTime=checkTime=now();dirty=true;lastPress=-1;
 if(!paint()){pauseFX();return false;}
 if(!publishFormat("resume")){
  trace.line("FORMAT_FAILED format=%s",formatName());
  if(!staticCursor){pauseFX();return false;}
  staticCursor=false;
  if(!publishFormat("fallback")){pauseFX();return false;}
  saveOption(L"PixelCursor",0);
 }
 tooltip();return true;
}
bool advance(V p,bool down,double t,double dt){
 bool moved=motion.started&&(motion.prev.x!=p.x||motion.prev.y!=p.y);
 if(moved)pass.lastMove=t;
 // Windows still handles hit testing and drag actions for the selected role.
 motion.update(p,down,dt,clickFX,lower,upper,curve,springFX,dragStretch,chosenWidth());
 if((nativeMove.active||nativeMove.waiting)&&pass.visual==VIS_NORMAL){
  // A short title-bar drag must not resume halfway through a hidden
  // ripple, squash or old stretch on the first ANI frame after release.
  motion.age=2.;motion.pressAge=10.;motion.squash=motion.rate=0.;
  if(nativeMove.steady()){motion.amount=0.;motion.pose=Motion::StretchPose();}
 }
 bool movingShape=pass.visual==VIS_NORMAL||pass.visual==VIS_LINK||
                  (pass.visual==VIS_PRECISION&&pass.visualRole==1);
 if(material==Solid&&motionBlur&&movingShape&&!motion.reversing&&!nativeMove.steady())
  draw.exposure.resolve(p,dt,motion.turnRate);
 else draw.exposure.reset();
 // A press that beat the hover check needs no new cursor image.
 if(nativeMove.waiting&&!dirty&&pass.visual==VIS_NORMAL&&isRest)return true;
 return paint();
}
void tick(){
 double t=now();
 if(t-checkTime>.55){
  checkTime=t;
  if(!ours()||WaitForSingleObject(guardian,0)!=WAIT_TIMEOUT){
   trace.line("AUDIT_FAIL arrowOrGuard=1");pauseFX();return;
  }
  for(int i=1;i<roleCount;i++)if(slots[i].installed&&!matches(i,true)){
   trace.line("AUDIT_FAIL role=%d",i);pauseFX();return;
  }
  if(trace.detailed())trace.line("AUDIT GetIconInfo cost_us=%.0f",(now()-t)*1.e6);
 }
 double dt=t-prevTime;prevTime=t;
 CURSORINFO ci={sizeof(ci)};
 if(!GetCursorInfo(&ci)){
  DWORD error=GetLastError();++trace.errors;
  trace.line("POLL_FAIL error=%lu",error);return;
 }
 int current=displayRole(ci);
 V p(ci.ptScreenPos.x,ci.ptScreenPos.y);
 int key=GetSystemMetrics(SM_SWAPBUTTON)?VK_RBUTTON:VK_LBUTTON;
 bool down=(GetAsyncKeyState(key)&0x8000)!=0||(lastPress>0&&t-lastPress<.06);
 if(usePixels())inputPanel.refresh(t,down);
 dragStart.observe(current,down,t);
 HWND under=ci.flags==CURSOR_SHOWING?rootWindowAt(ci.ptScreenPos):NULL;
 nativeMove.observe(ci,identify(ci.hCursor),down,under,t,dt);
 trace.poll(ci,down,dragStart.window!=NULL,t);
 if(ci.flags!=CURSOR_SHOWING){
  panelRoute.select(NULL,-1,t);
  cursorImage.checked=false;pixel.hide();
  if(motion.started&&!dirty&&dragStart.waitForRole(t))return;
  if(motion.started||dirty){
   trace.line("RESET reason=hidden_or_suppressed flags=%lu",ci.flags);
   pass=Passage();motion=Motion();
   if(!paint()||!syncRoles(t,-1,true))pauseFX();
  }
  dirty=false;lastPress=-1;return;
 }
 bool changedRole=pass.role!=current;
 updateVisual(current,under,t);
 if(changedRole||trace.lastVisual!=pass.visual){
  trace.line("VISUAL role=%d visual=%d transition=%d keepArrow=%d",current,pass.visual,int(pass.transition(t)),int(dragStart.keepArrow(t)));
  trace.lastVisual=pass.visual;
 }
 bool idle=!changedRole&&!samplesDesktop()&&!dirty&&!motion.active()&&!pass.needsFrame(t)&&motion.started&&
           (isRest||pass.visual!=VIS_NORMAL)&&p.x==motion.prev.x&&p.y==motion.prev.y&&down==motion.held;
 if(!idle){
  lastPress=-1;
  if(!advance(p,down,t,dt)){pauseFX();return;}
 }
 // Even an idle cursor needs a new display route when Win+V opens over it.
 bool input=usePixels()&&inputPanel.touches(ci.ptScreenPos,lastMask,revision,t);
 panelRoute.select(under,identify(ci.hCursor),t,input);
 if((!idle||bridges.pending||usePixels())&&!syncRoles(t,current))pauseFX();
 dirty=false;
}
void toggle(){
 if(enabled)pauseFX();
 else if(!resumeFX())MessageBox(win,L"无法启用动效，请退出后重新打开。",title,MB_ICONWARNING);
}
// Integer-only IPC. This process owns the settings file and validates each change.
bool setShortcut(bool on){
 if(on==hot)return true;
 if(on){
  if(!RegisterHotKey(win,1,MOD_CONTROL|MOD_ALT|MOD_NOREPEAT,VK_F9))return false;
 }else if(!UnregisterHotKey(win,1))return false;
 hot=on;
 return true;
}
int getValue(int id){
 if(id==29)return int(motionBlur);
 if(id==28)return int(staticCursor);
 if(id==26)return trace.good()?int(trace.markers):-1;
 if(id==27)return int(trace.hotkey);
 if(id==15)return int(dragStretch);
 if(id==22)return refraction;
 if(id==23)return blur;
 if(id==24)return unavailableSince>0&&now()-unavailableSince>.5;
 if(id==25)return int(smoothInvert);
 switch(id){
  case OpenOnLaunch:return openOnLaunch;
  case HotkeyEnabled:return hotkeyEnabled;
  case AlwaysOnTop:return alwaysOnTop;
  case Acrylic:return acrylic;
 }
 int vals[]={int(enabled),sz,int(trail),int(clickFX),int(outline),material,int(springFX),
             elasticity,lower,upper,curve,chosenWidth(),autoWidth,int(hot)};
 return id>=0&&id<14?vals[id]:-1;
}
int setValue(int id,int val){
 if(id==0){if(enabled!=(val!=0))toggle();return getValue(0);}
 if(id==28)return switchFormat(val!=0)?int(staticCursor):-1;
 if(id==29){
  bool on=val!=0;
  if(motionBlur==on)return on;
  if(!saveOption(L"MotionBlur",on))return -1;
  motionBlur=on;draw.exposure.reset();
  dirty=true;interactive=true;return on;
 }
 if(id==25){
  bool on=val!=0;
  if(smoothInvert==on)return on;
  if(!saveOption(L"SmoothInvert",on))return -1;
  smoothInvert=on;
  if(material==Invert){
   if(!on)desktop.stop();
   bridges.reset=true;
   unavailableSince=0;dirty=true;interactive=true;
  }
  return on;
 }
 if(id==22||id==23){
  val=max(0,min(100,val));
  if(val==getValue(id))return val;
  if(!saveOption(id==22?L"GlassRefraction":L"GlassBlur",val))return -1;
  (id==22?refraction:blur)=val;
  dirty=true;interactive=true;return val;
 }
 if(id>=OpenOnLaunch&&id<=Acrylic){
  const wchar_t *keys[]={L"OpenOnLaunch",L"HotkeyEnabled",L"AlwaysOnTop",L"Acrylic"};
  bool *options[]={&openOnLaunch,&hotkeyEnabled,&alwaysOnTop,&acrylic};
  const int index=id-OpenOnLaunch;
  const bool on=val!=0,wasHot=hot;
  if(id==HotkeyEnabled&&!setShortcut(on))return -2;
  if(*options[index]!=on&&!saveOption(keys[index],on)){
   if(id==HotkeyEnabled)setShortcut(wasHot);
   return -1;
  }
  *options[index]=on;
  return on;
 }
 if(id==15){
  val=val!=0;
  if(dragStretch==bool(val))return val;
  if(!saveOption(L"DragStretch",val))return -1;
  dragStretch=val;dirty=true;interactive=true;return val;
 }
 if(id<1||id>10)return -1;
 const wchar_t *keys[]={L"",L"Size",L"Stretch",L"Click",L"Outline",L"Material",L"Bounce",L"Elasticity",L"StartSpeed",L"FullSpeed",L"Curve"};
 const int lo[]={0,0,0,0,0,0,0,5,200,lower+200,0},hi[]={1,5,1,1,1,Liquid,1,100,upper-200,5000,2};
 val=max(lo[id],min(hi[id],val));
 if(val==getValue(id))return val;
 if(!saveOption(keys[id],val))return -1;
 switch(id){
  case 1:sz=val;break;
  case 2:trail=val;motion.amount=0;motion.pose=Motion::StretchPose();motion.streak=false;motion.fastTime=0;break;
  case 3:clickFX=val;motion.age=2;break;
  case 4:outline=val;break;
  case 5:
   if(samplesDesktop())desktop.stop();
   inputPanel=InputPanel();
   draw.exposure.reset();
   bridges.reset=true;
   material=val;unavailableSince=0;
   break;
  case 6:springFX=val;motion.squash=motion.rate=0;motion.pressAge=10;break;
  case 7:elasticity=val;break;
  case 8:lower=val;break;
  case 9:upper=val;break;
  case 10:curve=val;break;
 }
 dirty=true;interactive=true;
 return getValue(id);
}
HWND findPanel(){
 if(!panelProcess)return NULL;
 HWND h=FindWindow(NULL,L"Waterdrop · 水滴指针");
 DWORD pid=0;if(h)GetWindowThreadProcessId(h,&pid);
 return pid&&pid==GetProcessId(panelProcess)?h:NULL;
}
void settingsPanel(){
 if(panelProcess&&WaitForSingleObject(panelProcess,0)==WAIT_TIMEOUT){
  HWND h=findPanel();
  if(h){ShowWindowAsync(h,IsIconic(h)?SW_RESTORE:SW_SHOW);SetForegroundWindow(h);}
  return;
 }
 if(panelProcess){CloseHandle(panelProcess);panelProcess=NULL;}
 wchar_t path[MAX_PATH+40]={},cmd[MAX_PATH+100];
 if(!GetModuleFileName(NULL,path,MAX_PATH)||!wcsrchr(path,L'\\'))return;
 lstrcpy(wcsrchr(path,L'\\')+1,L"Waterdrop.Settings.exe");
 wsprintfW(cmd,L"\"%s\" %lu",path,GetCurrentProcessId());
 STARTUPINFOW si={};si.cb=sizeof(si);PROCESS_INFORMATION pi={};
 if(CreateProcess(path,cmd,NULL,NULL,FALSE,0,NULL,NULL,&si,&pi)){
  AllowSetForegroundWindow(pi.dwProcessId);panelProcess=pi.hProcess;CloseHandle(pi.hThread);
 }else MessageBox(win,L"请将 Waterdrop.Settings.exe 与 Waterdrop.exe 放在同一文件夹。",title,MB_ICONWARNING);
}
void showMenu(){
 if(menu)return;
 trace.line("TRAY_OPEN");
 if(enabled&&!usePixels()){
  if(nativeMove.active)dirty=true;
  nativeMove=NativeMove();pass=Passage();motion=Motion();
  if(!paint()||!syncRoles(now(),-1,true))pauseFX();
 }
 menu=true;
 HMENU m=CreatePopupMenu();
 AppendMenu(m,MF_STRING|MF_GRAYED,0,L"Waterdrop  ·  5.31_GPT  标题栏预切换版");
 wchar_t status[100];
 if(!trace.good())lstrcpyW(status,L"日志写入失败");
 else wsprintfW(status,L"%s    ·    已标记 %u 次",enabled?L"正在记录":L"已暂停",trace.markers);
 AppendMenu(m,MF_STRING|MF_GRAYED,0,status);
 AppendMenu(m,MF_STRING|(enabled?0:MF_GRAYED),5,L"A  ·  双帧 ANI");
 AppendMenu(m,MF_STRING|(enabled?0:MF_GRAYED),6,material==Invert&&!smoothInvert?L"B  ·  原生反色 CUR":L"B  ·  像素锁定");
 CheckMenuRadioItem(m,5,6,staticCursor?6:5,MF_BYCOMMAND);
 AppendMenu(m,MF_SEPARATOR,0,NULL);
 AppendMenu(m,MF_STRING|((trace.good()&&enabled)?0:MF_GRAYED),3,trace.hotkey?L"标记刚才的闪烁\tCtrl+Alt+F10":L"标记刚才的闪烁");
 AppendMenu(m,MF_STRING|(trace.folder[0]?0:MF_GRAYED),4,L"打开诊断日志文件夹");
 AppendMenu(m,MF_SEPARATOR,0,NULL);
 AppendMenu(m,MF_STRING,2,L"打开设置");SetMenuDefaultItem(m,2,FALSE);
 AppendMenu(m,MF_STRING,1,enabled?(hot?L"暂停，恢复原指针\tCtrl+Alt+F9":L"暂停，恢复原指针"):(hot?L"启用水滴指针\tCtrl+Alt+F9":L"启用水滴指针"));
 AppendMenu(m,MF_SEPARATOR,0,NULL);
 AppendMenu(m,MF_STRING,9,L"退出并还原");
 POINT p;GetCursorPos(&p);SetForegroundWindow(win);
 if(enabled&&usePixels())SetTimer(win,pixelTimer,10,NULL);
 int r=TrackPopupMenu(m,TPM_RETURNCMD|TPM_NONOTIFY|TPM_RIGHTBUTTON,p.x,p.y,0,win,NULL);
 KillTimer(win,pixelTimer);
 PostMessage(win,WM_NULL,0,0);DestroyMenu(m);menu=false;
 if(r==1)toggle();
 if(r==2)settingsPanel();
 if(r==3){trace.mark("tray");tooltip();}
 if((r==5||r==6)&&!switchFormat(r==6)){
  if(enabled&&usePixels())pauseFX();
  MessageBoxW(win,enabled?L"无法应用所选格式，已恢复原模式。":L"无法恢复光标格式，动效已暂停。",title,MB_ICONWARNING);
 }
 if(r==4){
  trace.flushSoon();
  if((INT_PTR)ShellExecuteW(win,L"open",trace.folder,NULL,NULL,SW_SHOWNORMAL)<=32)
   MessageBoxW(win,trace.folder,L"诊断日志文件夹",MB_OK|MB_ICONINFORMATION);
 }
 if(r==9)PostMessage(win,WM_CLOSE,0,0);
}
LRESULT CALLBACK proc(HWND h,UINT msg,WPARAM w,LPARAM l){
 if((msg==restartMsg&&restartMsg)||(msg==WM_TIMER&&w==trayRetryTimer&&trayRetries>0)){
  if(Shell_NotifyIcon(NIM_ADD,&ni)||Shell_NotifyIcon(NIM_MODIFY,&ni)){
   if(trayRetries>0)KillTimer(h,trayRetryTimer);
   trayRetries=0;
  }else if(msg==WM_TIMER&&--trayRetries==0){
   KillTimer(h,trayRetryTimer);
   DestroyWindow(h); // Restore the cursors if the tray never becomes available.
  }
  return 0;
 }
 switch(msg){
 case WM_TIMER:
  if(w==releaseRaiseTimer){
   KillTimer(h,releaseRaiseTimer);
   if(!followPixels(true))pauseFX();
   return 0;
  }
  if(w==pixelTimer&&menu&&!followPixels(true))pauseFX();
  return 0;
 case panelGet:return w==14?(int)motion.speed:getValue((int)w);
 case panelSet:{
  int result=setValue((int)w,(int)l);
  trace.line("SETTING id=%d result=%d",int(w),result);
  if(w==5||w==25)trace.lastSource=-9;
  return result;
 }
 case openPanel:settingsPanel();return 0;
 case WM_INPUT:{
  if(enabled){
   interactive=true;
   if(usePixels()&&pixel.ready()){
    // Position changes need no mask upload and must not wait for the next
    // animation sample. Coalesce very high report rates to one move per ms.
    static double lastMove=0;
    double stamp=now();
    if(stamp-lastMove>=.001){
     lastMove=stamp;
     if(!followPixels()){pauseFX();break;}
    }
   }
   RAWINPUT in;UINT bytes=sizeof(in);
   if(GetRawInputData((HRAWINPUT)l,RID_INPUT,&in,&bytes,sizeof(RAWINPUTHEADER))==sizeof(in)&&in.header.dwType==RIM_TYPEMOUSE){
    bool swapped=GetSystemMetrics(SM_SWAPBUTTON)!=0;
    if(in.data.mouse.usButtonFlags&(swapped?RI_MOUSE_RIGHT_BUTTON_DOWN:RI_MOUSE_LEFT_BUTTON_DOWN)){
     lastPress=now();trace.raw(true);
     if(!followPixels(true))pauseFX();
    }
    if(in.data.mouse.usButtonFlags&(swapped?RI_MOUSE_RIGHT_BUTTON_UP:RI_MOUSE_LEFT_BUTTON_UP)){
     trace.raw(false);
     // Flyouts often open after the actual release, when the mouse is still.
     if(enabled&&usePixels()&&pixel.ready())SetTimer(h,releaseRaiseTimer,35,NULL);
    }
   }
  }
  break;}
 case WM_DISPLAYCHANGE:trace.line("DISPLAY_CHANGE");desktop.stop();refreshMonitor=NULL;readSize();bridges.reset=true;dirty=true;interactive=true;break;
 case WM_SETTINGCHANGE:trace.line("SYSTEM_SETTING_CHANGE");refreshMonitor=NULL;readSize();dirty=true;interactive=true;break;
 case WM_HOTKEY:
  if(w==1&&hot)toggle();
  else if(w==CursorTrace::MarkKey&&trace.hotkey&&enabled){trace.mark("hotkey");tooltip();}
  return 0;
 case tray:
  if(l==WM_RBUTTONUP||l==WM_CONTEXTMENU)showMenu();
  else if(l==WM_LBUTTONUP||l==NIN_SELECT||l==NIN_KEYSELECT)settingsPanel();
  return 0;
 case WM_CANCELMODE:if(menu)EndMenu();break;
 case WM_CLOSE:DestroyWindow(h);return 0;
 case WM_ENDSESSION:if(w)pauseFX();return 0;
 case WM_DESTROY:
  if(findPanel())PostMessage(findPanel(),WM_CLOSE,0,0);
  pauseFX();trace.stop();Shell_NotifyIcon(NIM_DELETE,&ni);if(hot)UnregisterHotKey(h,1);
  PostQuitMessage(0);return 0;
 }
 return DefWindowProc(h,msg,w,l);
}
int WINAPI WinMain(HINSTANCE instance,HINSTANCE,LPSTR,int){
 app=instance;
 int argc=0;
 LPWSTR *argv=CommandLineToArgvW(GetCommandLineW(),&argc);
 if(!argv)return 1;
 bool isGuard=argc==3&&!lstrcmpiW(argv[1],L"/guard");
 bool quiet=argc==2&&!lstrcmpiW(argv[1],L"/silent");
 bool forcePanel=argc==2&&!lstrcmpiW(argv[1],L"/settings");
 bool exitRequested=argc==2&&!lstrcmpiW(argv[1],L"/exit");
 DWORD pidToWatch=isGuard?wcstoul(argv[2],NULL,10):0;
 LocalFree(argv);
 if(isGuard)return guard(pidToWatch);
 HANDLE unique=CreateMutex(NULL,FALSE,L"Local\\Waterdrop.Inverted.Cursor.1");
 if(!unique)return 1;
 if(GetLastError()==ERROR_ALREADY_EXISTS){
  HWND h=FindWindow(cls,NULL);
  if(h){
   DWORD pid=0;GetWindowThreadProcessId(h,&pid);
   HANDLE old=OpenProcess(SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
   wchar_t currentPath[MAX_PATH]={},oldPath[MAX_PATH]={};DWORD oldChars=MAX_PATH;
   GetModuleFileNameW(NULL,currentPath,MAX_PATH);
   bool differentBuild=old&&QueryFullProcessImageNameW(old,0,oldPath,&oldChars)&&lstrcmpiW(currentPath,oldPath)!=0;
   if(differentBuild){
    // A newer release takes over cleanly instead of silently forwarding its
    // launch to an older process that owns the shared system cursor handles.
    PostMessage(h,WM_CLOSE,0,0);
    DWORD stopped=WaitForSingleObject(old,5000);CloseHandle(old);
    if(stopped!=WAIT_OBJECT_0){CloseHandle(unique);MessageBoxW(NULL,L"旧版水滴指针仍未退出，请先从托盘菜单退出旧版，再启动新版。",title,MB_ICONWARNING);return 6;}
    CloseHandle(unique);Sleep(120);
    unique=CreateMutex(NULL,FALSE,L"Local\\Waterdrop.Inverted.Cursor.1");
    if(!unique||GetLastError()==ERROR_ALREADY_EXISTS){if(unique)CloseHandle(unique);MessageBoxW(NULL,L"旧版正在退出，请稍后再启动新版。",title,MB_ICONWARNING);return 7;}
   }else{
    if(old)CloseHandle(old);
    AllowSetForegroundWindow(pid);
    if(exitRequested)PostMessage(h,WM_CANCELMODE,0,0);
    if(!quiet)PostMessage(h,exitRequested?WM_CLOSE:openPanel,0,0);
    CloseHandle(unique);return 0;
   }
  }else{
   CloseHandle(unique);return 0;
  }
 }
 if(exitRequested){CloseHandle(unique);return 0;}
 loadConfig();
 QueryPerformanceFrequency(&freq);
 WNDCLASS wc={};wc.hInstance=app;wc.lpszClassName=cls;wc.lpfnWndProc=proc;
 if(!RegisterClass(&wc))return 2;
 win=CreateWindowEx(WS_EX_TOOLWINDOW,cls,title,WS_POPUP,0,0,0,0,NULL,NULL,app,NULL);
 if(!win)return 3;
 ni.cbSize=sizeof(ni);ni.hWnd=win;ni.uID=8;ni.uFlags=NIF_ICON|NIF_MESSAGE|NIF_TIP;
 ni.uCallbackMessage=tray;ni.hIcon=(HICON)LoadImage(app,MAKEINTRESOURCE(1),IMAGE_ICON,0,0,LR_DEFAULTSIZE|LR_SHARED);
 restartMsg=RegisterWindowMessage(L"TaskbarCreated");
 if(!Shell_NotifyIcon(NIM_ADD,&ni)){
  // Explorer may still be starting at sign-in. Keep dispatching window messages.
  if(!quiet||!SetTimer(win,trayRetryTimer,500,NULL))return 4;
  trayRetries=20;
 }
 setShortcut(hotkeyEnabled);
 RAWINPUTDEVICE mouse={1,2,RIDEV_INPUTSINK,win};
 RegisterRawInputDevices(&mouse,1,sizeof(mouse));
 if(!startGuard()){
  DestroyWindow(win);MessageBoxW(NULL,L"启动失败：无法建立系统指针恢复守护进程。请检查安全软件拦截，并重新尝试。",title,MB_ICONWARNING);return 5;
 }
 if(!trace.start(win)){
  DestroyWindow(win);MessageBoxW(NULL,L"无法创建诊断日志，请将诊断版文件夹放在可写目录中。",title,MB_ICONWARNING);return 8;
 }
 if(!resumeFX()){
  DestroyWindow(win);MessageBoxW(NULL,L"启动失败：系统光标资源初始化失败。已恢复可恢复的原始光标，请确认桌面已解锁后再试。",title,MB_ICONWARNING);return 5;
 }
 if(!quiet&&(openOnLaunch||forcePanel))PostMessage(win,openPanel,0,0);
 typedef HANDLE (WINAPI *TimerFn)(LPSECURITY_ATTRIBUTES,LPCWSTR,DWORD,DWORD);
 TimerFn makeTimer=(TimerFn)GetProcAddress(GetModuleHandle(L"kernel32.dll"),"CreateWaitableTimerExW");
 HANDLE timer=makeTimer?makeTimer(NULL,NULL,2,TIMER_ALL_ACCESS):NULL;
 HMODULE winmm=NULL;bool periodRaised=false;
 if(!timer){
  winmm=LoadLibraryW(L"winmm.dll");
  typedef UINT (WINAPI *PeriodFn)(UINT);
  PeriodFn begin=winmm?(PeriodFn)GetProcAddress(winmm,"timeBeginPeriod"):NULL;
  periodRaised=begin&&begin(1)==0;
 }
 MSG msg;
 bool done=false;
 double next=now();
 while(!done){
  for(int limit=0;limit<80&&PeekMessage(&msg,NULL,0,0,PM_REMOVE);limit++){
   if(msg.message==WM_QUIT){done=true;break;}
   TranslateMessage(&msg);DispatchMessage(&msg);
  }
  if(done)break;
  if(!enabled){MsgWaitForMultipleObjectsEx(0,NULL,INFINITE,QS_ALLINPUT,MWMO_INPUTAVAILABLE);next=now();continue;}
  double t=now();
  POINT schedulePoint={};
  if(GetCursorPos(&schedulePoint)){
   // In A mode there is no pixel layer reporting positions between ticks.
   if(!staticCursor&&material==Solid&&motionBlur&&interactive)
    draw.exposure.sample(V(schedulePoint.x,schedulePoint.y));
   bool changed=updateRefresh(schedulePoint);
   if(changed)trace.line("MONITOR refresh_hz=%.2f",refreshHz);
   if(changed&&(motion.active()||pass.needsFrame(t))){
    next=prevTime+refreshInterval;
    while(next<=t)next+=refreshInterval;
   }
  }
  // A primary press starts a new interaction; prime the cursor and capture
  // before waiting out the remainder of an idle or animation interval.
  if(interactive&&lastPress>0&&t-lastPress<.060)next=min(next,t);
  else if(interactive&&next>prevTime+refreshInterval)next=prevTime+refreshInterval;
  if(t>=next){
   double scheduled=next;
   interactive=false;
   tick();
   double after=now();
   if(trace.detailed()&&(after-t>.004||t-scheduled>.008))
    trace.line("TIMING tick_us=%.0f late_us=%.0f",(after-t)*1.e6,(t-scheduled)*1.e6);
   if(motion.active()||pass.needsFrame(after)){
    next=scheduled+refreshInterval;
    while(next<=after)next+=refreshInterval;
   }else if(samplesDesktop()&&motion.started){
    // The content can move even when the cursor is completely at rest.
    double period=1./min(60.,max(30.,refreshHz));
    next=scheduled+period;
    if(next<=after)next+=period*(1.+floor((after-next)/period));
   }else next=after+.033;
   // Finish propagating a settled pose without waiting through several
   // 33 ms idle polls. Animated and live-sampling loops keep their cadence.
   if(bridges.pending&&!samplesDesktop()&&!motion.active()&&!pass.needsFrame(after))
    next=min(next,max(after+.001,bridges.due));
  }
  double remain=next-now();
  if(remain<=0)continue;
  LARGE_INTEGER when;when.QuadPart=-(LONGLONG)(remain*10000000+1);
  if(timer&&SetWaitableTimer(timer,&when,0,NULL,NULL,FALSE))
   MsgWaitForMultipleObjectsEx(1,&timer,INFINITE,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
  else MsgWaitForMultipleObjectsEx(0,NULL,max<DWORD>(1,(DWORD)floor(remain*1000)),QS_ALLINPUT,MWMO_INPUTAVAILABLE);
 }
 if(timer)CloseHandle(timer);
 if(periodRaised){
  typedef UINT (WINAPI *PeriodFn)(UINT);
  PeriodFn end=(PeriodFn)GetProcAddress(winmm,"timeEndPeriod");if(end)end(1);
 }
 if(winmm)FreeLibrary(winmm);
 if(panelProcess)CloseHandle(panelProcess);
 if(guardian)CloseHandle(guardian);
 return 0;
}
