#include "shape.h"
#include "native_cursor.h"
#include "desktop_tile.h"
#include "invert.h"
#include "pixel_cursor.h"
#include "click_ripple.h"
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
int sz=0;
bool outline=false,springFX=true,dragStretch=false;
bool clickRipple=false,rawButtons=false,primaryHeld=false;
water::Ripples ripples;
water::Parameters rippleParams;
enum Material { Solid=0, Invert=1, Liquid=2 };
int material=Invert,refraction=70,blur=55;
bool staticCursor=false;
PixelCursor pixel;
bool smoothInvert=true,motionBlur=true;
bool samplesDesktop(){return material==Liquid||(material==Invert&&smoothInvert);}
// Native unsmoothed XOR stays on the system cursor without requesting
// pointer samples. Click waves use their own bounded, transient capture.
bool usePixels(){return staticCursor&&(material==Solid||samplesDesktop());}
const char *formatName(){return usePixels()?"CUR_PIXEL":staticCursor?"CUR_XOR":"ANI";}
DesktopTile desktop;
LiquidLens lens;
hdr::CursorGamut hdrGamut;
AlphaInverse alphaInverse;
double unavailableSince=0;
// Preview settings share the current material's profile, not its live motion.
enum ProfileOption { PreviewSpeed=16, PreviewRadius=17, ReturnSpeed=30, ClickRipple=37, RippleUnavailable=38,
                     RippleRange=39, RippleFrequency=40, RippleAmplitude=41, GlassStatus=42,
                     GlassWhiteNits=43, GlassGamut=44, GlassReferenceCheck=45 };
int previewSpeed=1600,previewRadius=60,returnSpeed=100;
enum SystemOption { OpenOnLaunch=18, HotkeyEnabled, AlwaysOnTop, Acrylic, LoggingEnabled=36 };
bool openOnLaunch=true,hotkeyEnabled=true,alwaysOnTop=false,acrylic=true;
bool loggingEnabled=false;
const UINT traceError=WM_APP+43;
int lower=1100,upper=2400,curve=1,elasticity=65;
const UINT panelGet=WM_APP+40,panelSet=WM_APP+41,openPanel=WM_APP+42;
HANDLE panelProcess=NULL;
int autoWidth=54;
wchar_t settings[MAX_PATH]={};
int readSetting(const wchar_t *key,int def,int maxVal,const wchar_t *section=L"Waterdrop"){
 unsigned int n=GetPrivateProfileInt(section,key,def,settings);
 return n<=(unsigned)maxVal?(int)n:def;
}
bool saveOption(const wchar_t *key,int n,const wchar_t *section=L"Waterdrop"){
 if(!settings[0])return false;
 wchar_t value[16];wsprintfW(value,L"%d",n);
 return WritePrivateProfileString(section,key,value,settings);
}
const wchar_t *profileSection(){
 static const wchar_t *const names[]={L"Solid",L"Invert",L"Liquid"};
 return names[material];
}
int readProfile(const wchar_t *key,int def,int maxVal){
 // Legacy settings seed all three materials. Never write profile changes
 // back to the seed, even before the other materials have been opened.
 return readSetting(key,readSetting(key,def,maxVal),maxVal,profileSection());
}
bool saveProfile(const wchar_t *key,int value){
 return saveOption(key,value,profileSection());
}
void loadProfile(){
 const int strength=readProfile(L"Motion",1,2);
 sz=readProfile(L"Size",0,5);
 trail=readProfile(L"Stretch",1,1)!=0;clickFX=readProfile(L"Click",1,1)!=0;
 outline=readProfile(L"Outline",0,1)!=0;
 smoothInvert=readProfile(L"SmoothInvert",1,1)!=0;
 motionBlur=readProfile(L"MotionBlur",1,1)!=0;
 refraction=readProfile(L"GlassRefraction",70,100);
 blur=readProfile(L"GlassBlur",55,100);
 springFX=readProfile(L"Bounce",1,1)!=0;
 clickRipple=readProfile(L"ClickRipple",0,1)!=0;
 rippleParams.range=max(50,readProfile(L"RippleRange",100,200));
 rippleParams.frequency=max(50,readProfile(L"RippleFrequency",100,250));
 rippleParams.amplitude=max(10,readProfile(L"RippleAmplitude",100,200));
 dragStretch=readProfile(L"DragStretch",0,1)!=0;
 elasticity=max(5,readProfile(L"Elasticity",65,100));
 curve=readProfile(L"Curve",1,2);
 lower=max(StretchSettings::minStart,readProfile(L"StartSpeed",strength==0?1500:strength==2?800:1100,StretchSettings::maxFull-StretchSettings::gap));
 upper=max(lower+StretchSettings::gap,readProfile(L"FullSpeed",strength==0?3300:strength==2?1750:2400,StretchSettings::maxFull));
 returnSpeed=max(StretchSettings::minReturn,readProfile(L"ReturnSpeed",100,StretchSettings::maxReturn));
 previewSpeed=max(300,readProfile(L"PreviewSpeed",1600,4000));
 previewRadius=max(20,readProfile(L"PreviewRadius",60,150));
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
 autoWidth=max(24,min(72,(int)floor(base*.60*dpi/96.*factor+.5)));
}
void loadConfig(){
 readSize();
 DWORD n=GetModuleFileName(NULL,settings,MAX_PATH);
 if(!n||n>=MAX_PATH-6){settings[0]=0;return;}
 wchar_t *end=wcsrchr(settings,L'\\');
 if(!end){settings[0]=0;return;}
 lstrcpy(end+1,L"Waterdrop.ini");
 material=readSetting(L"Material",readSetting(L"Invert",1,1),Liquid);
 staticCursor=readSetting(L"PixelCursor",0,1)!=0;
 loadProfile();
 openOnLaunch=readSetting(L"OpenOnLaunch",1,1)!=0;
 hotkeyEnabled=readSetting(L"HotkeyEnabled",1,1)!=0;
 alwaysOnTop=readSetting(L"AlwaysOnTop",0,1)!=0;
 acrylic=readSetting(L"Acrylic",1,1)!=0;
 loggingEnabled=readSetting(L"LoggingEnabled",0,1)!=0;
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
// This belongs to the output, not to a glass appearance preset. Keep
// 0 available for drivers already matching the desktop's primaries.
wchar_t gamutKey[64]={};
int gamutStrength=100;
bool canCompensate(){
 return enabled&&material==Liquid&&!usePixels()&&gamutKey[0]&&desktop.hdr10On(refreshMonitor);
}
double refreshHz=60.,refreshInterval=1./(60.*1.04);
bool updateRefresh(POINT p){
 HMONITOR monitor=MonitorFromPoint(p,MONITOR_DEFAULTTONEAREST);
 if(monitor==refreshMonitor)return false;
 refreshMonitor=monitor;
 double hz=60.;MONITORINFOEXW info={};info.cbSize=sizeof(info);
 DEVMODEW mode={};mode.dmSize=sizeof(mode);
 gamutKey[0]=0;
 if(monitor&&GetMonitorInfoW(monitor,(LPMONITORINFO)&info)){
  if(EnumDisplaySettingsW(info.szDevice,ENUM_CURRENT_SETTINGS,&mode)&&mode.dmDisplayFrequency>=30&&mode.dmDisplayFrequency<=1000)
   hz=mode.dmDisplayFrequency;
  const wchar_t *name=wcsrchr(info.szDevice,L'\\');
  wsprintfW(gamutKey,L"Gamut_%s",name?name+1:info.szDevice);
  gamutStrength=readSetting(gamutKey,100,100,L"HDR");
 }
 refreshHz=hz;refreshInterval=1./max(30.,min(1000.,hz*1.04));
 return true;
}
// The shared Windows handles keep their identity when SetSystemCursor changes
// their images. Back up each distinct role; never swap the app's hit testing.
const int roleCount=12;
const WORD roleId[roleCount]={32512,32513,32642,32643,32644,32645,32646,32514,32650,32515,32631,32649};
struct Slot{
 HCURSOR handle,original;
 bool installed,anchor;
 DWORD side,hx,hy,revision;
};
Slot slots[roleCount]={};
DWORD revision=0;
#include "diagnostics.h"
// A regular topmost window cannot reliably cover the shell's flyout
// surfaces. Hand just the current shared role to the Windows cursor plane.
// Never change the user's PixelCursor setting or reopen the layered window.
struct PanelRoute {
 HWND root=NULL;
 int role=-1;
 bool shell=false,blocked=false,excluded=false,candidate=false;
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
         !lstrcmpiW(name,L"StartMenuExperienceHost.exe")||!lstrcmpiW(name,L"ActionCenter.exe");
 }
 void select(HWND under,int actual,double t){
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
  int next=root&&(shell||blocked)&&actual>=0?actual:-1;
  if(trace.active&&next!=role)
   trace.line("PANEL_NATIVE active=%d role=%d shell=%d above=%d",int(next>=0),next,int(shell),int(blocked));
  role=next;
 }
 bool anchorFor(int i)const{return usePixels()&&i!=role;}
} panelRoute;
bool matches(int i,bool exact){
 ICONINFO info={};
 if(!GetIconInfo(LoadCursor(NULL,MAKEINTRESOURCE(roleId[i])),&info))return false;
 BITMAP bm={};GetObject(info.hbmMask,sizeof(bm),&bm);
 DeleteObject(info.hbmMask);if(info.hbmColor)DeleteObject(info.hbmColor);
 if(!info.hbmColor||bm.bmWidth!=bm.bmHeight)return false;
 // Track each slot separately when a fallback changes its native format.
 if(exact)return DWORD(bm.bmWidth)==slots[i].side&&
                 info.xHotspot==slots[i].hx&&info.yHotspot==slots[i].hy;
 // The recovery process has no per-slot history. Recognize either canvas.
 if(bm.bmWidth!=N&&bm.bmWidth!=aniSide)return false;
 DWORD inset=(bm.bmWidth-N)/2;
 return info.xHotspot>=inset&&info.xHotspot<inset+N&&
        info.yHotspot>=inset&&info.yHotspot<inset+N;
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
 if(!loggingEnabled)lstrcpyW(ni.szTip,enabled?L"水滴指针":L"水滴指针  ·  已暂停");
 else if(!trace.good())lstrcpyW(ni.szTip,L"水滴指针  ·  诊断日志不可用");
 else if(!enabled)lstrcpy(ni.szTip,L"水滴指针  ·  诊断已暂停");
 else wsprintfW(ni.szTip,L"水滴指针  ·  已标记 %u 次  ·  右键标记",trace.markers);
 Shell_NotifyIcon(NIM_MODIFY,&ni);
}
NativeCursor<aniSide> aniCursor;
NativeCursor<N> pixelCursor;
int resourceSide(){return staticCursor?N:aniSide;}
int resourceInset(){return staticCursor?0:aniInset;}
HCURSOR toNative(const Mask &frame,bool panel=false){
 if(!staticCursor)return aniCursor.make(frame,false,revision);
 // Keep B's transparent anchors, XOR and temporary shell ANI at 192px.
 return pixelCursor.make(frame,!panel,revision);
}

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
 double pressedAt=-1;
 bool fromArrow=false,prime=false;
 void observe(int current,bool down,double t){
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
} dragStart;

// A private handle describes who owns the visible cursor, not a new arrow
// role. Give short hidden intervals the same continuity window. Never key
// this interval by HCURSOR: an application can change handles during a drag.
struct RoleGap {
 double since=-1.,quietSince=0.;
 V last;
 bool expired=false,wasDown=false,wasShowing=false;
 bool active()const{return since>=0.;}
 bool timedOut(bool showing,V p,bool down,double t){
  if(!active()){
   since=quietSince=t;
   trace.line("ROLE_GAP begin kind=%s prior=%d stretch=%.3f",
              showing?"private":"hidden",pass.role,motion.pose.amount);
  }
  // A hidden frame after a long private drag gets its own grace period.
  if(showing!=wasShowing)quietSince=t;
  if(showing&&(down||wasDown||last.x!=p.x||last.y!=p.y)){
   quietSince=t;
   if(expired&&wasDown&&down){motion.reset(p);motion.held=true;}
   expired=false;
  }
  last=p;wasDown=down;wasShowing=showing;
  // Do not discard a slow return or a drag just because it lasts >250 ms.
  if(!expired&&t-quietSince>=.250&&(!showing||!motion.active()))expired=true;
  return expired;
 }
 void finish(int current,V p,bool down,double t){
  trace.line("ROLE_GAP end role=%d elapsed_ms=%.1f expired=%d stretch=%.3f",
             current,(t-since)*1000.,int(expired),motion.pose.amount);
  // A button held across a long hidden interval is not a new click.
  if(expired&&wasDown&&down){motion.reset(p);motion.held=true;}
  *this=RoleGap();
 }
} roleGap;
bool busyFrame(){
 return draw.exposure.active()||(trail&&motion.stretching())||(clickFX&&motion.age<.24)||
        (springFX&&(motion.squash!=0||motion.rate!=0))||pass.visual!=VIS_NORMAL||pass.transition(now());
}
bool installFrame(int i,const Mask &frame){
 Slot &r=slots[i];
 if(r.installed&&!matches(i,true)){trace.line("SLOT_MISMATCH role=%d",i);return false;}
 HCURSOR cursor=toNative(frame,usePixels()&&i==panelRoute.role);
 if(!cursor){trace.line("CREATE_FAIL format=%s role=%d error=%lu",formatName(),i,GetLastError());return false;}
 double begin=trace.active?now():0.;
 BOOL ok=SetSystemCursor(cursor,roleId[i]);
 if(trace.active)trace.publish(i,begin,ok,ok?0:GetLastError());
 if(!ok){DestroyCursor(cursor);return false;}
 r.installed=true;r.anchor=panelRoute.anchorFor(i);
 r.side=resourceSide();r.hx=frame.hx+resourceInset();r.hy=frame.hy+resourceInset();
 r.revision=revision;
 return true;
}
// Compare with the last submitted frame, never the previous sample. Small
// changes can accumulate but a moving contour or hotspot always wins.
bool sameGlassPixels(const Mask &candidate,const Mask &last){
 if(candidate.hx!=last.hx||candidate.hy!=last.hy||memcmp(candidate.a,last.a,sizeof(last.a)))return false;
 for(int i=0;i<N*N;i++){
  DWORD a=candidate.b[i],b=last.b[i];
  if(a==b)continue;
  if((a>>24)!=(b>>24))return false;
  for(int s=0;s<=16;s+=8)if(abs(int((a>>s)&255)-int((b>>s)&255))>1)return false;
 }
 return true;
}
bool paint(){
 if(!motion.started)draw.exposure.reset();
 bool resting=!busyFrame();
 bool glass=material==Liquid;
 double t=now();
 HWND moving=!glass&&motion.started&&motion.held?dragStart.window:NULL;
 // The title bar follows the hotspot. A new cropped desktop image on
 // every tick can replace an otherwise identical ANI hundreds of times.
 // Restrict the hold to a system move, never a resize or text selection.
 bool pin=moving&&!staticCursor&&material==Invert&&smoothInvert&&
          pass.visual==VIS_NORMAL&&(pass.role==0||(pass.role==6&&dragStart.fromArrow));
 if(!pin)desktop.releaseMove(t);
 if((!samplesDesktop()||(pin&&desktop.pinned(moving)))&&owns&&!dirty&&isRest&&resting)return true;
 isRest=resting;
 static Mask frame;
 // Smooth inversion and glass both start with a neutral coverage mask.
 draw.rawMask=samplesDesktop();draw.keyline=outline&&!draw.rawMask;draw.invert=material!=Solid;draw.bounce=springFX?elasticity:0;
 double mix=pass.blend(t);
 double width=chosenWidth();
 if(mix>=.999)draw.render(motion,frame,width,trail,clickFX,pass.visual,pass.visualRole,max(0.,t-pass.visualSince),motion.held);
 else draw.renderMorph(motion,frame,width,trail,clickFX,
  pass.fromVisual,pass.fromRole,pass.fromPhase+max(0.,t-pass.transitionAt),
  pass.visual,pass.visualRole,max(0.,t-pass.visualSince),motion.held,mix,
  pass.customSource?pass.fromPoints:NULL);
 if(samplesDesktop()){
  GlassImage background;
  static bool previousLive=false;
  bool unchanged=false;
  if(motion.started){
   background=desktop.image((int)motion.prev.x,(int)motion.prev.y,frame,t,refreshHz,
                            pass.moving(t)||motion.speed>2.||motion.pose.amount>.01,unchanged,moving,
                            !glass&&dragStart.prime,pin,glass,motion.vel*(-1.));
   dragStart.prime=false;
  }
  if(!motion.started||background.pixels)unavailableSince=0;
  else if(!unavailableSince)unavailableSince=t;
  bool cacheUsed=false,alignedWindow=false;
  if(glass){
   if(trace.active&&background.pixels){
    int route=int(desktop.colorRoute());
    UINT white=desktop.whiteLevel();
    hdr::Probe probe=desktop.colorProbe();
    if(route!=trace.lastColor||white!=trace.lastWhite||probe!=trace.lastProbe){
     const char *names[]={"gdi","hdr-fp16","gdi-unavailable","gdi-pointer","gdi-format","gdi-white","gdi-wait"};
     trace.line("GLASS_COLOR path=%s sdrWhiteLevel=%u dxgiSpace=%d mode=%d advanced=%d config=%ld whiteStatus=%ld reportedWhite=%u hr=%08lx gamut_pct=%d",
                names[route],white,probe.space,probe.mode,probe.enabled,probe.path,probe.whiteStatus,
                probe.white,(unsigned long)probe.error,canCompensate()?gamutStrength:0);
     trace.lastColor=route;trace.lastWhite=white;trace.lastProbe=probe;
    }
   }
   bool reuse=previousLive&&unchanged;
   previousLive=background.pixels!=NULL;
   if(reuse&&owns&&!dirty&&lens.lastWidth==width&&lens.lastOutline==outline&&
      frame.same(lens.geometry))return true;
   lens.apply(draw,frame,width,outline,background,refraction,blur,desktop.surroundings(frame),desktop.transmission());
   // Only adjust the native cursor's colored lens pixels. Leave linear
   // readback, optics, click rings, coverage and the WPF reference alone.
   if(gamutStrength&&canCompensate()){
    const float mix=gamutStrength*.01f;
    for(int i=0;i<lens.count;i++){
     DWORD &pixel=frame.b[lens.rays[i].k];
     pixel=hdrGamut.adjust(pixel,mix);
    }
   }
   if(trace.active)trace.glassSample(background,frame);
  }else{
   previousLive=false;
   DragOffset drag;
   RECT before,after;
   bool aligned=moving&&!desktop.holdingSample()&&desktop.capturedRect(moving,before)&&GetWindowRect(moving,&after);
   alignedWindow=aligned;
   // Reuse only the background, never the rendered frame. The click spring
   // and the ripple keep advancing while the first move sample is pending.
   if(!motion.held||aligned)desktop.clearPress();
   if(aligned){
    drag.track(before,after,(int)motion.prev.x-frame.hx,(int)motion.prev.y-frame.hy);
   }else if(!desktop.holdingSample()&&motion.held&&(moving||!background.pixels)){
    GlassImage prior=desktop.pressImage(frame,t);
    if(prior.pixels){background=prior;cacheUsed=true;}
   }
   alphaInverse.apply(draw,frame,outline,background,(drag.dx||drag.dy)?&drag:NULL);
  }
  if(trace.active){
   int source=background.pixels&&desktop.holdingSample()?(desktop.pinned(moving)?4:5):
              cacheUsed?3:alignedWindow?2:background.pixels?1:0;
   if(source!=trace.lastSource){
    const char *names[]={"fallback","desktop","window","press-cache","move-held","move-refresh"};
    trace.line("BACKGROUND source=%s",names[source]);
    trace.lastSource=source;
   }
  }
 }
 if(owns&&frame.same(lastMask))return true;
 if(glass&&owns&&!dirty&&resting&&sameGlassPixels(frame,lastMask))return true;
 ++revision;
 trace.frame(frame);
 lastMask=frame;return true;
}
int identify(HCURSOR h){
 if(!h)return -1;
 for(int i=0;i<roleCount;i++)if(h==slots[i].handle)return i;
 return -1;
}
// Keep private handles distinct from the shared arrow throughout routing.
int displayRole(const CURSORINFO &ci){
 return ci.flags==CURSOR_SHOWING?identify(ci.hCursor):-1;
}
bool staleRole(int i){
 const Slot &r=slots[i];
 return r.handle&&r.original&&(!r.installed||r.anchor!=panelRoute.anchorFor(i)||
        r.side!=DWORD(resourceSide())||(!r.anchor&&r.revision!=revision));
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
 bool higher=trace.active&&pixel.hasHigherWindow();
 if(!pixel.present(lastMask,revision,p,raise)){
  trace.line("PIXEL_PRESENT_FAILED error=%lu",GetLastError());
  return false;
 }
 if(trace.active&&higher!=pixel.hasHigherWindow())
  trace.line("PIXEL_ORDER higherWindow=%d",int(pixel.hasHigherWindow()));
 return true;
}
bool syncRoles(double t,int current,bool preload=false){
 if(usePixels()&&(!pixel.ready()||preload||bridges.reset)){
  if(!pixel.prepare(lastMask,revision,samplesDesktop()||clickRipple)){
   trace.line("PIXEL_PREPARE_FAILED error=%lu sampled=%d",GetLastError(),int(samplesDesktop()||clickRipple));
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
 if(preload||bridges.reset){
  bridges=RoleBridges();
  for(int i=1;i<roleCount;i++)if(!syncRole(i))return false;
  pixel.close();
  return true;
 }
 if(desktop.pinned(dragStart.window)){
  // All roles are still installed. Update only the active one and the
  // arrow during capture. Resume background propagation on release.
  bridges.pending=true;
  return true;
 }
 // Preserve the title-bar handoff, even if another role is next in line.
 if(current==0&&dragStart.fromArrow&&dragStart.starting(t)&&!syncRole(6))return false;
 // Every slot remains installed. Avoid spending the visible frame's
 // budget publishing a moving glass texture to unrelated roles.
 if(material==Liquid&&(pass.moving(t)||motion.active()||pass.needsFrame(t)||desktop.retained())){
  bridges.pending=true;
  return true;
 }
 // A background sample can change every tick. Rotate through at most two
 // inactive slots per batch, always publishing the newest available frame.
 // Do not leave transient click rings or stretched tails in idle slots.
 bridges.pending=false;
 int batch=material==Liquid?1:2;
 int budget=t>=bridges.due?batch:0;
 if(budget){
  for(int n=0;n<roleCount-1&&budget>0;n++){
   int i=bridges.next;
   if(++bridges.next==roleCount)bridges.next=1;
   if(!staleRole(i))continue;
   if(!syncRole(i))return false;
   --budget;
  }
  if(budget<batch)bridges.due=t+(material==Liquid?.040:.012);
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
  else if(isResizeRole(current)&&!(current==6&&dragStart.keepArrow(t)))target=VIS_RESIZE;
 }
 pass.select(target,current,t);
}
void pauseFX(){
 ripples.stop();
 KillTimer(win,pixelTimer);
 KillTimer(win,releaseRaiseTimer);
 panelRoute=PanelRoute();
 cursorImage.checked=false;
 releaseAll();
 pixel.close();
 trace.pause();
 desktop.stop();unavailableSince=0;
 isRest=false;pass=Passage();roleGap=RoleGap();dragStart=DragStart();bridges=RoleBridges();
 enabled=false;motion=Motion();tooltip();
}
// Force a new publication even if the stationary cursor is byte-for-byte
// unchanged. Resuming must also replace every preloaded bridge.
bool publishFormat(const char *reason){
 panelRoute=PanelRoute();
 cursorImage.checked=false;
 const Mask &resource=usePixels()?pixel.anchor:lastMask;
 int side=resourceSide(),inset=resourceInset();
 trace.line("FORMAT_BEGIN reason=%s format=%s width=%d hx=%d hy=%d",reason,formatName(),side,resource.hx+inset,resource.hy+inset);
 SetLastError(ERROR_SUCCESS);
 HCURSOR test=toNative(resource);
 DWORD resourceError=test?ERROR_SUCCESS:GetLastError();
 ICONINFO info={};BITMAP bitmap={};
 SetLastError(ERROR_SUCCESS);
 bool read=test&&GetIconInfo(test,&info);
 if(test&&!read)resourceError=GetLastError();
 if(read&&info.hbmMask&&!GetObject(info.hbmMask,sizeof(bitmap),&bitmap))resourceError=GetLastError();
 bool valid=read&&info.hbmColor&&bitmap.bmWidth==side&&bitmap.bmHeight==side&&
            info.xHotspot==DWORD(resource.hx+inset)&&info.yHotspot==DWORD(resource.hy+inset);
 trace.line("RESOURCE format=%s size=%ldx%ld hx=%lu hy=%lu valid=%d created=%d read=%d error=%lu",formatName(),
            bitmap.bmWidth,bitmap.bmHeight,info.xHotspot,info.yHotspot,int(valid),int(test!=NULL),int(read),resourceError);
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
bool resumeFX(){
 if(!guardian||WaitForSingleObject(guardian,0)!=WAIT_TIMEOUT)return false;
 for(int i=0;i<roleCount;i++){
  Slot &r=slots[i];r.handle=LoadCursor(NULL,MAKEINTRESOURCE(roleId[i]));
  if(!r.handle&&(i==10||i==11))continue;
  if(!r.handle||!(r.original=CopyIcon(r.handle))){releaseAll();return false;}
 }
 arrow=slots[0].handle;
 trace.resume();
 owns=false;enabled=true;motion=Motion();pass=Passage();roleGap=RoleGap();
 primaryHeld=(GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON)?VK_RBUTTON:VK_LBUTTON)&0x8000)!=0;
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
void trackMotion(V p,bool down,double t,double dt){
 bool moved=motion.started&&(motion.prev.x!=p.x||motion.prev.y!=p.y);
 if(moved)pass.lastMove=t;
 // Windows still handles hit testing and drag actions for the selected role.
 motion.update(p,down,dt,clickFX,lower,upper,curve,springFX,dragStretch,chosenWidth(),returnSpeed);
}
bool advance(V p,bool down,double t,double dt){
 trackMotion(p,down,t,dt);
 bool movingShape=pass.visual==VIS_NORMAL||pass.visual==VIS_LINK||
                  (pass.visual==VIS_PRECISION&&pass.visualRole==1);
 if(material==Solid&&motionBlur&&movingShape&&!motion.reversing)
  draw.exposure.resolve(p,dt,motion.turnRate);
 else draw.exposure.reset();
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
  if(trace.active){DWORD error=GetLastError();++trace.errors;trace.line("POLL_FAIL error=%lu",error);}
  return;
 }
 const bool showing=ci.flags==CURSOR_SHOWING;
 const int actual=displayRole(ci);
 int current=actual;
 // On the legacy pixel path the shell can copy a transparent anchor.
 // Preserve its visible fallback; a real private image stays app-owned.
 if(showing&&actual<0&&usePixels()&&!cursorImage.useNative(ci.hCursor))current=0;
 V p(ci.ptScreenPos.x,ci.ptScreenPos.y);
 int key=GetSystemMetrics(SM_SWAPBUTTON)?VK_RBUTTON:VK_LBUTTON;
 bool pressed=(GetAsyncKeyState(key)&0x8000)!=0;
 bool down=pressed||(lastPress>0&&t-lastPress<.06);
 // Fallback only on systems without raw mouse input. The 60 ms extension
 // used by the cursor spring must never create an extra screen ripple.
 if(!rawButtons&&clickRipple&&pressed&&!primaryHeld&&showing&&!menu)
  ripples.press(ci.ptScreenPos,t,chosenWidth(),refreshHz,rippleParams);
 primaryHeld=pressed;
 dragStart.observe(current,down,t);
 trace.poll(ci,down,dragStart.window!=NULL,t);
 if(!showing){
  panelRoute.select(NULL,-1,t);
  cursorImage.checked=false;pixel.hide();
 }
 if(current<0){
  if(roleGap.timedOut(showing,p,down,t)){
   if(motion.started||pass.role>=0||dirty){
    trace.line("RESET reason=%s flags=%lu",showing?"private_idle":"hidden_timeout",ci.flags);
    pass=Passage();motion=Motion();
    if(!paint()||!syncRoles(t,-1,true))pauseFX();
   }
   dirty=false;lastPress=-1;return;
  }
  if(!showing){
   // Consume each position once, without presenting a hidden pointer.
   // Otherwise the first visible tick measures the whole gap as one step.
   if(motion.started)trackMotion(p,down,t,dt);
   draw.exposure.reset();lastPress=-1;
   return;
  }
 }else if(roleGap.active()){
  roleGap.finish(current,p,down,t);
  dirty=true; // Repaint even if Windows returns the same role at rest.
 }
 bool changedRole=current>=0&&pass.role!=current;
 HWND under=rootWindowAt(ci.ptScreenPos);
 // Advance the existing morph, but never select VIS_NORMAL for a private
 // image. The first known role after the gap decides the next transition.
 if(current>=0)updateVisual(current,under,t);
 if(trace.active&&(changedRole||trace.lastVisual!=pass.visual)){
  trace.line("VISUAL role=%d visual=%d transition=%d keepArrow=%d",current,pass.visual,int(pass.transition(t)),int(dragStart.keepArrow(t)));
  trace.lastVisual=pass.visual;
 }
 bool idle=!changedRole&&!samplesDesktop()&&!dirty&&!motion.active()&&!pass.needsFrame(t)&&motion.started&&
           (isRest||pass.visual!=VIS_NORMAL)&&p.x==motion.prev.x&&p.y==motion.prev.y&&down==motion.held;
 if(!idle){
  lastPress=-1;
  if(!advance(p,down,t,dt)){pauseFX();return;}
 }
 panelRoute.select(under,actual,t);
 // Keep the previous role ready along with the arrow. No private handle is
 // passed to SetSystemCursor, and the application keeps its own hit testing.
 int bridge=current>=0?current:pass.role;
 if((!idle||bridges.pending||usePixels())&&!syncRoles(t,bridge))pauseFX();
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
// Keep the requested state separate from a failed or paused recorder.
int setLogging(bool on){
 if(on==loggingEnabled&&(!on||trace.good()))return int(on);
 if(on){
  if(!trace.start())return -3;
  if(!loggingEnabled&&!saveOption(L"LoggingEnabled",1)){trace.stop();return -1;}
  loggingEnabled=true;
  if(enabled)trace.resume();
 }else{
  trace.pause();trace.stop();
  loggingEnabled=false;
  if(!saveOption(L"LoggingEnabled",0)){tooltip();return -4;}
 }
 tooltip();return int(on);
}
int getValue(int id){
 if(id==GlassWhiteNits)return desktop.colorRoute()==hdr::LinearHDR?int((desktop.whiteLevel()*80+500)/1000):0;
 if(id==GlassGamut)return canCompensate()?gamutStrength:101;
 if(id==GlassReferenceCheck){
  if(!enabled||material!=Liquid||!panelProcess||!motion.started||motion.speed>35.)return 0;
  POINT p={};
  if(!GetCursorPos(&p))return 0;
  HWND under=WindowFromPoint(p);
  DWORD pid=0;
  if(!under||!GetWindowThreadProcessId(under,&pid)||pid!=GetProcessId(panelProcess))return 0;
  int match=desktop.referenceMatch(p);
  if(trace.active&&match&&match!=trace.lastReference){
   trace.line("GLASS_CHECK input=%s gamut_pct=%d",match==1?"match":"different",canCompensate()?gamutStrength:0);
   trace.lastReference=match;
  }
  return match;
 }
 if(id==GlassStatus){
  if(!enabled||material!=Liquid)return 0;
  hdr::Probe p=desktop.colorProbe();
  if(desktop.colorRoute()==hdr::LinearHDR)return p.white?1:2;
  if(p.mode==2||p.space==12)return 3;
  if(p.mode==0||p.space==0)return 4;
  return 5;
 }
 if(id==ClickRipple)return clickRipple;
 if(id==RippleUnavailable)return int(ripples.unavailable());
 if(id==RippleRange)return rippleParams.range;
 if(id==RippleFrequency)return rippleParams.frequency;
 if(id==RippleAmplitude)return rippleParams.amplitude;
 if(id==LoggingEnabled)return !loggingEnabled?0:trace.good()?1:2;
 if(id==ReturnSpeed)return returnSpeed;
 if(id==PreviewSpeed)return previewSpeed;
 if(id==PreviewRadius)return previewRadius;
 if(id==29)return int(motionBlur);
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
// Presets snapshot effective values, including values inherited from a
// pre-5.40 INI. Live profile edits never write to the snapshot sections.
enum PresetAction { PresetState=31, SavePreset, ApplyPreset, ReplacePreset, ClearPreset };
struct PresetField { int id; const wchar_t *key; int lo,hi; };
const PresetField presetFields[]={
 {1,L"Size",0,5},{2,L"Stretch",0,1},{3,L"Click",0,1},{4,L"Outline",0,1},
 {6,L"Bounce",0,1},{7,L"Elasticity",5,100},{ClickRipple,L"ClickRipple",0,1},
 {RippleRange,L"RippleRange",50,200},{RippleFrequency,L"RippleFrequency",50,250},
 {RippleAmplitude,L"RippleAmplitude",10,200},
 {8,L"StartSpeed",StretchSettings::minStart,StretchSettings::maxFull-StretchSettings::gap},
 {9,L"FullSpeed",StretchSettings::minStart+StretchSettings::gap,StretchSettings::maxFull},
 {10,L"Curve",0,2},{15,L"DragStretch",0,1},{PreviewSpeed,L"PreviewSpeed",300,4000},
 {PreviewRadius,L"PreviewRadius",20,150},{22,L"GlassRefraction",0,100},
 {23,L"GlassBlur",0,100},{25,L"SmoothInvert",0,1},{29,L"MotionBlur",0,1},
 {ReturnSpeed,L"ReturnSpeed",StretchSettings::minReturn,StretchSettings::maxReturn}
};
struct Preset {
 int values[RippleAmplitude+1]={};
 bool used=false,valid=false;
 void capture(){
  for(const auto &field:presetFields)values[field.id]=getValue(field.id);
  used=valid=true;
 }
 bool matches()const{
  if(!valid)return false;
  for(const auto &field:presetFields)if(values[field.id]!=getValue(field.id))return false;
  return true;
 }
 void read(const wchar_t *section){
  wchar_t keys[512]={};
  used=GetPrivateProfileStringW(section,NULL,L"",keys,512,settings)>0;
  valid=used;
  if(!used)return;
  for(const auto &field:presetFields){
   // A 5.54 preset uses the original pulse. Earlier presets have no wave.
   int fallback=field.id==ClickRipple?0:field.id>=RippleRange&&field.id<=RippleAmplitude?100:-1;
   int n=readSetting(field.key,fallback,field.hi,section);
   if(n<field.lo){valid=false;return;}
   values[field.id]=n;
  }
  valid=values[9]>=values[8]+StretchSettings::gap;
 }
 bool write(const wchar_t *section,bool live)const{
  if(!valid||!settings[0])return false;
  // Commit the two speed thresholds and the other controls in one call.
  // Preserve any unrelated live keys from other versions.
  wchar_t block[4096]={},old[4096]={};
  size_t pos=0;
  for(const auto &field:presetFields){
   if(pos+32>=4096)return false;
   pos+=wsprintfW(block+pos,L"%s=%d",field.key,values[field.id])+1;
  }
  if(live){
   if(GetPrivateProfileSectionW(section,old,4096,settings)>=4094)return false;
   for(const wchar_t *entry=old;*entry;entry+=wcslen(entry)+1){
    const wchar_t *sep=wcschr(entry,L'=');
    bool known=false;
    for(const auto &field:presetFields)
     if(sep&&wcslen(field.key)==size_t(sep-entry)&&!_wcsnicmp(entry,field.key,sep-entry)){known=true;break;}
    if(known)continue;
    size_t length=wcslen(entry)+1;
    if(pos+length>=4096)return false;
    memcpy(block+pos,entry,length*sizeof(wchar_t));pos+=length;
   }
  }
  block[pos]=0;
  return WritePrivateProfileSectionW(section,block,settings)!=FALSE;
 }
};
void activateProfile(int nextMaterial){
 ripples.stop();
 bool wasSampling=samplesDesktop(),switching=material!=nextMaterial;
 if(wasSampling&&switching)desktop.stop();
 material=nextMaterial;loadProfile();
 if(wasSampling&&!switching&&!samplesDesktop())desktop.stop();
 draw.exposure.reset();
 bridges.reset=true;unavailableSince=0;trace.lastSource=trace.lastColor=trace.lastGlass=-9;
 if(motion.started){
  bool held=motion.held;
  motion.reset(motion.prev);motion.held=held;
 }
 dirty=true;interactive=true;
}
struct PresetBank {
 Preset slots[3];
 int loaded=-1;
 void name(int i,wchar_t *out)const{wsprintfW(out,L"%s.Preset%d",profileSection(),i+1);}
 int state(){
  // No disk reads on slider changes.
  int flags=0;
  for(int i=0;i<3;i++){
   if(loaded!=material){
    wchar_t section[32];name(i,section);slots[i].read(section);
   }
   if(slots[i].used)flags|=1<<i;
   if(slots[i].matches())flags|=8<<i;
   if(slots[i].used&&!slots[i].valid)flags|=64<<i;
  }
  loaded=material;
  return flags;
 }
 int command(int action,int index){
  // A stale panel command cannot modify another material.
  if(index<material*3||index>=material*3+3||!settings[0])return -1;
  int i=index-material*3;
  loaded=-1;
  wchar_t section[32];name(i,section);
  Preset saved;saved.read(section);
  if(action==ApplyPreset){
   if(!saved.valid||!saved.write(profileSection(),true))return -1;
   activateProfile(material);
  }else if(action==ClearPreset){
   if(!WritePrivateProfileStringW(section,NULL,NULL,settings))return -1;
  }else if(action==SavePreset||action==ReplacePreset){
   if(action==SavePreset&&saved.used)return -1;
   saved.capture();
   if(!saved.write(section,false))return -1;
  }else return -1;
  return state();
 }
} presets;
int setValue(int id,int val){
 if(id==GlassGamut){
  if(!canCompensate()||val<0||val>100)return -1;
  POINT p={};
  if(!GetCursorPos(&p)||MonitorFromPoint(p,MONITOR_DEFAULTTONEAREST)!=refreshMonitor)return -1;
  if(val==gamutStrength)return val;
  if(!saveOption(gamutKey,val,L"HDR"))return -1;
  gamutStrength=val;dirty=true;interactive=true;
  trace.lastColor=-1;
  return val;
 }
 if(id>=RippleRange&&id<=RippleAmplitude){
  const wchar_t *key=id==RippleRange?L"RippleRange":id==RippleFrequency?L"RippleFrequency":L"RippleAmplitude";
  int &setting=id==RippleRange?rippleParams.range:id==RippleFrequency?rippleParams.frequency:rippleParams.amplitude;
  val=max(id==RippleAmplitude?10:50,min(id==RippleFrequency?250:200,val));
  if(setting!=val&&!saveProfile(key,val))return -1;
  setting=val;
  return val;
 }
 if(id==ClickRipple){
  bool on=val!=0;
  if(clickRipple==on)return on;
  if(!saveProfile(L"ClickRipple",on))return -1;
  clickRipple=on;
  if(usePixels()){bridges.reset=true;dirty=true;interactive=true;}
  if(!on)ripples.stop();
  return on;
 }
 if(id==LoggingEnabled)return setLogging(val!=0);
 if(id>=SavePreset&&id<=ClearPreset)return presets.command(id,val);
 if(id==0){if(enabled!=(val!=0))toggle();return getValue(0);}
 if(id==ReturnSpeed||id==PreviewSpeed||id==PreviewRadius){
  const wchar_t *key=id==ReturnSpeed?L"ReturnSpeed":id==PreviewSpeed?L"PreviewSpeed":L"PreviewRadius";
  int &setting=id==ReturnSpeed?returnSpeed:id==PreviewSpeed?previewSpeed:previewRadius;
  if(id==ReturnSpeed)val=max(StretchSettings::minReturn,min(StretchSettings::maxReturn,val));
  else if(id==PreviewSpeed)val=max(300,min(4000,val));
  else val=max(20,min(150,val));
  if(setting!=val&&!saveProfile(key,val))return -1;
  setting=val;
  return val;
 }
 if(id==29){
  bool on=val!=0;
  if(motionBlur==on)return on;
  if(!saveProfile(L"MotionBlur",on))return -1;
  motionBlur=on;draw.exposure.reset();
  dirty=true;interactive=true;return on;
 }
 if(id==25){
  bool on=val!=0;
  if(smoothInvert==on)return on;
  if(!saveProfile(L"SmoothInvert",on))return -1;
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
  if(!saveProfile(id==22?L"GlassRefraction":L"GlassBlur",val))return -1;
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
  if(!saveProfile(L"DragStretch",val))return -1;
  dragStretch=val;dirty=true;interactive=true;return val;
 }
 if(id<1||id>10)return -1;
 const wchar_t *keys[]={L"",L"Size",L"Stretch",L"Click",L"Outline",L"Material",L"Bounce",L"Elasticity",L"StartSpeed",L"FullSpeed",L"Curve"};
 const int lo[]={0,0,0,0,0,0,0,5,StretchSettings::minStart,lower+StretchSettings::gap,0};
 const int hi[]={1,5,1,1,1,Liquid,1,100,upper-StretchSettings::gap,StretchSettings::maxFull,2};
 val=max(lo[id],min(hi[id],val));
 if(val==getValue(id))return val;
 if(id==5){
  if(!saveOption(keys[id],val))return -1;
 }else if(!saveProfile(keys[id],val))return -1;
 switch(id){
  case 1:sz=val;break;
  case 2:trail=val;motion.amount=0;motion.pose=Motion::StretchPose();motion.streak=false;motion.fastTime=0;break;
  case 3:clickFX=val;motion.age=2;break;
  case 4:outline=val;break;
  case 5:activateProfile(val);break;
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
 if(enabled&&!usePixels()){pass=Passage();roleGap=RoleGap();motion=Motion();if(!paint()||!syncRoles(now(),-1,true))pauseFX();}
 menu=true;
 HMENU m=CreatePopupMenu();
 AppendMenu(m,MF_STRING|MF_GRAYED,0,L"Waterdrop  ·  5.59_GPT");
 if(loggingEnabled){
  wchar_t status[100];
  if(!trace.good())lstrcpyW(status,L"诊断日志不可用");
  else wsprintfW(status,L"%s    ·    已标记 %u 次",enabled?L"正在记录":L"已暂停",trace.markers);
  AppendMenu(m,MF_STRING|MF_GRAYED,0,status);
 }
 AppendMenu(m,MF_SEPARATOR,0,NULL);
 if(loggingEnabled)AppendMenu(m,MF_STRING|((trace.good()&&enabled)?0:MF_GRAYED),3,L"标记刚才的闪烁");
 bool hasLogs=trace.hasFolder();
 if(hasLogs)AppendMenu(m,MF_STRING,4,L"打开诊断日志文件夹");
 if(loggingEnabled||hasLogs)AppendMenu(m,MF_SEPARATOR,0,NULL);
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
 if(r==3&&trace.active){trace.mark("tray");tooltip();}
 if(r==4&&hasLogs){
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
 case traceError:
  if(trace.thread&&!trace.good()){trace.stop();tooltip();}
  return 0;
 case panelGet:
  if(w==PresetState)return presets.state();
  return w==14?(int)motion.speed:getValue((int)w);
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
     if(clickRipple&&!menu){
      CURSORINFO ci={sizeof(ci)};
      if(GetCursorInfo(&ci)&&ci.flags==CURSOR_SHOWING){
       // GetMessagePos belongs to this down event. CursorInfo can already
       // be farther along a fast drag by the time we drain the input queue.
       DWORD packed=GetMessagePos();
       POINT hit={short(LOWORD(packed)),short(HIWORD(packed))};
       if(!MonitorFromPoint(hit,MONITOR_DEFAULTTONULL)||
          abs(hit.x-ci.ptScreenPos.x)>512||abs(hit.y-ci.ptScreenPos.y)>512)
        hit=ci.ptScreenPos;
       ripples.press(hit,lastPress,chosenWidth(),refreshHz,rippleParams);
      }
     }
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
 case WM_DISPLAYCHANGE:ripples.stop();trace.line("DISPLAY_CHANGE");desktop.stop();refreshMonitor=NULL;readSize();bridges.reset=true;dirty=true;interactive=true;break;
 case WM_SETTINGCHANGE:trace.line("SYSTEM_SETTING_CHANGE");refreshMonitor=NULL;readSize();dirty=true;interactive=true;break;
 case WM_HOTKEY:
  if(w==1&&hot)toggle();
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
 rawButtons=RegisterRawInputDevices(&mouse,1,sizeof(mouse))!=FALSE;
 if(!startGuard()){
  DestroyWindow(win);MessageBoxW(NULL,L"启动失败：无法建立系统指针恢复守护进程。请检查安全软件拦截，并重新尝试。",title,MB_ICONWARNING);return 5;
 }
 // Diagnostics are optional. An unwritable log must never block startup.
 if(loggingEnabled)trace.start();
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
   if(changed){
    trace.lastColor=-1;trace.lastReference=0;
    trace.line("MONITOR refresh_hz=%.2f",refreshHz);
   }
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
   if(trace.active)trace.glassTiming(t,after);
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
