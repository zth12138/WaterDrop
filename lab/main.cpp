// Waterdrop 5.34_Lab. Separate executable, same recovery and resource layout
// as 5.33. Nothing in the production motion/role scheduler runs in this build.
#include "../shape.h"
const wchar_t *cls=L"Waterdrop.Inverted.Cursor.1",*title=L"Waterdrop Lab";
const UINT tray=WM_APP+13;
const UINT_PTR trayRetryTimer=1;
int trayRetries=0;
HWND win;
NOTIFYICONDATAW ni={};
UINT restartMsg;
HINSTANCE app;
HANDLE guardian=NULL,panelProcess=NULL;
const UINT labGet=WM_APP+200,labSet=WM_APP+201,openPanel=WM_APP+42;
const wchar_t *panelTitle=L"Waterdrop · 光标实验室";
wchar_t settings[MAX_PATH]={}; // Executable path used only to locate logs.
bool enabled=false,hot=false,menu=false;
int selected=1,shortcuts=0,observation[5]={};
unsigned marks[5]={},trials=0;
const wchar_t *labels[]={L"",L"A1   双帧 ANI · 固定",L"A2   单帧 CUR · 固定",
                        L"A3   双帧 ANI · 重复",L"A4   单帧 CUR · 重复"};
bool single(){return selected==2||selected==4;}
bool repeating(){return selected>=3;}
const char *formatName(){return single()?"CUR":"ANI";}
const int widthPx=36;
double nativeScale=1.;
void readScale(){
 HKEY key=NULL;
 DWORD base=48,n=sizeof(base),type=0;
 if(RegOpenKeyEx(HKEY_CURRENT_USER,L"Control Panel\\Cursors",0,KEY_QUERY_VALUE,&key)==ERROR_SUCCESS){
  if(RegQueryValueEx(key,L"CursorBaseSize",NULL,&type,(LPBYTE)&base,&n)!=ERROR_SUCCESS||type!=REG_DWORD||base>256)base=48;
  RegCloseKey(key);
 }
 nativeScale=max(1.,base/32.);
}
LARGE_INTEGER freq;
double now(){LARGE_INTEGER t;QueryPerformanceCounter(&t);return double(t.QuadPart)/freq.QuadPart;}
HMONITOR refreshMonitor=NULL;
double refreshHz=60.,refreshInterval=1./60.;
bool updateRefresh(POINT p){
 HMONITOR monitor=MonitorFromPoint(p,MONITOR_DEFAULTTONEAREST);
 if(monitor==refreshMonitor)return false;
 refreshMonitor=monitor;
 double hz=60.;MONITORINFOEXW info={};info.cbSize=sizeof(info);
 DEVMODEW mode={};mode.dmSize=sizeof(mode);
 if(monitor&&GetMonitorInfoW(monitor,(LPMONITORINFO)&info)&&EnumDisplaySettingsW(info.szDevice,ENUM_CURRENT_SETTINGS,&mode)&&mode.dmDisplayFrequency>=30&&mode.dmDisplayFrequency<=1000)
  hz=mode.dmDisplayFrequency;
 refreshHz=hz;refreshInterval=1./hz;
 return true;
}
// The shared Windows handles keep their identity when SetSystemCursor changes
// their images. Back up each distinct role; never swap the app's hit testing.
const int roleCount=12;
const WORD roleId[roleCount]={32512,32513,32642,32643,32644,32645,32646,32514,32650,32515,32631,32649};
struct Slot{
 HCURSOR handle,original;
 bool installed;
 DWORD hx,hy;
};
Slot slots[roleCount]={};
#include "trace.h"

bool matches(int i,bool exact){
 ICONINFO info={};
 if(!GetIconInfo(LoadCursor(NULL,MAKEINTRESOURCE(roleId[i])),&info))return false;
 BITMAP bm={};GetObject(info.hbmMask,sizeof(bm),&bm);
 DeleteObject(info.hbmMask);if(info.hbmColor)DeleteObject(info.hbmColor);
 return info.hbmColor && bm.bmWidth==N && bm.bmHeight==N &&
    info.xHotspot>5 && info.yHotspot>5 && info.xHotspot<N-5 && info.yHotspot<N-5 &&
    (!exact||(info.xHotspot==slots[i].hx&&info.yHotspot==slots[i].hy));
}
bool restoreRole(int i,HCURSOR original,bool exact){
 if(!matches(i,exact))return true;
 HCURSOR cp=CopyIcon(original);
 if(cp){
  BOOL ok=SetSystemCursor(cp,roleId[i]);
  if(!ok&&trace.good())trace.line("RESTORE_FAIL role=%d error=%lu",i,GetLastError());
  if(ok)return true;
 }
 if(cp)DestroyCursor(cp);
 return false;
}
bool releaseRole(int i){
 Slot &r=slots[i];
 if(!r.installed)return true;
 if(!restoreRole(i,r.original,true))return false;
 r.installed=false;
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
 if(!trace.good())lstrcpy(ni.szTip,L"Waterdrop Lab · 日志写入失败");
 else wsprintfW(ni.szTip,L"Waterdrop Lab · %s · %s · 本组标记 %u 次",
                 labels[selected],enabled?L"进行中":L"已暂停",marks[selected]);
 Shell_NotifyIcon(NIM_MODIFY,&ni);
}

// Build exactly two immutable resources. Windows consumes the HCURSOR on
// success, so create a fresh handle from identical resource bytes each time.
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
 int offset=0,length=0;
 bool build(const Mask &m,bool single){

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
   offset=68;length=4+dibBytes;
   return pos==offset+length;
  }
  if(pos+frameBytes!=total)return false;
  memcpy(data+pos,data+68,frameBytes);
  offset=0;length=total;return true;
 }
 HCURSOR create()const{
  // The Win32 loader accepts writable bytes. Keep the reference copy
  // isolated so no previous call can affect the next submitted image.
  alignas(4) static BYTE scratch[total];
  memcpy(scratch,data+offset,length);
  return (HCURSOR)CreateIconFromResourceEx(scratch,length,FALSE,0x30000,N,N,0);
 }
};
NativeCursor resources[2];
Mask images[2];
bool prepare(){
 readScale();
 static Draw draw;
 draw.invert=false;draw.keyline=true;draw.rawMask=false;draw.bounce=0;
 Motion rest;
 for(int i=0;i<2;++i){
  // Same outline, geometry, target size and physical origin as the 5.33
  // title-bar comparison. Only CUR gets the accessibility adjustment.
  double width=i?widthPx/nativeScale:widthPx;
  Mask &image=images[i];
  draw.render(rest,image,width,false,false);
  if(!resources[i].build(image,i!=0))return false;
  int count=0;
  for(int j=0;j<N*N;j++)if(image.b[j]>>24)++count;
  trace.line("RESOURCE format=%s target_px=%d raster_px=%.3f scale=%.3f hx=%d hy=%d inkPixels=%d bytes=%d",
             i?"CUR":"ANI",widthPx,width,i?nativeScale:1.,image.hx,image.hy,count,resources[i].length);
  if(!count||image.hx!=N/2||image.hy!=N/2)return false;
 }
 return true;
}

struct Metrics {
 unsigned ticks=0,missed=0,hidden=0,other=0,calls=0;
 double start=0.,sum=0.,peak=0.;
 void report(double t,bool force=false){
  double dt=t-start;
  if(!force&&dt<1.)return;
  if(dt>0.)trace.line("STATS ms=%.1f ticks=%u missed=%u hidden=%u other=%u calls=%u rate_hz=%.1f mean_us=%.1f max_us=%.1f",
      dt*1000.,ticks,missed,hidden,other,calls,calls/dt,calls?sum/calls:0.,peak);
  *this=Metrics();start=t;
 }
} stats;
double nextTick=0.,auditAt=0.;
bool install(int i,bool initial){
 Slot &r=slots[i];
 const NativeCursor &res=resources[single()];
 HCURSOR h=res.create();
 if(!h){trace.line("CREATE_FAIL role=%d error=%lu",i,GetLastError());return false;}
 double begin=now();
 BOOL ok=SetSystemCursor(h,roleId[i]);
 DWORD error=ok?0:GetLastError();
 double end=now(),cost=(end-begin)*1.e6;
 if(!initial){
  ++trace.sets;++stats.calls;stats.sum+=cost;stats.peak=max(stats.peak,cost);
 }
 if(!ok||initial||trace.detailed())
  trace.line("SET phase=%s role=%d format=%s ok=%d error=%lu cost_us=%.0f repeatSets=%u",
             initial?"preload":"repeat",i,formatName(),int(ok),error,cost,trace.sets);
 if(!ok){++trace.failed;DestroyCursor(h);return false;}
 r.installed=true;r.hx=images[single()].hx;r.hy=images[single()].hy;
 trace.installedAt[i]=end;return true;
}
void endTrial(){
 if(!enabled)return;
 stats.report(now(),true);
 trace.pause();enabled=false;
}
void pauseFX(){
 endTrial();
 releaseAll();
 if(win&&IsWindow(win))tooltip();
}
bool beginTrial(int group){
 if(group<1||group>4)return false;
 if(enabled&&selected==group)return true;
 if(!guardian||WaitForSingleObject(guardian,0)!=WAIT_TIMEOUT||!trace.good())return false;
 bool switching=enabled;
 endTrial();
 selected=group;
 InterlockedExchange(&trace.group,group);
 trace.sets=trace.moves=trace.moveStartSets=0;
 trace.line("TRIAL_BEGIN id=%u format=%s repeat=%d",++trials,formatName(),int(repeating()));
 if(!switching){
  // Complete the snapshot before installing the first role.
  for(int i=0;i<roleCount;i++){
   Slot &r=slots[i];r.handle=LoadCursor(NULL,MAKEINTRESOURCE(roleId[i]));
   if(!r.handle&&i>=10)continue;
   if(!r.handle||!(r.original=CopyIcon(r.handle)))return false;
  }
 }
 int installed=0;
 for(int i=0;i<roleCount;i++){
  Slot &r=slots[i];
  if(!r.handle)continue;
  if(r.installed&&!matches(i,true))return false;
  if(!install(i,true)){
   if(i<10||r.installed)return false;
   trace.line("UNSUPPORTED role=%d",i);
   r.handle=NULL;continue;
  }
  if(!matches(i,true)){trace.line("VERIFY_FAIL role=%d",i);return false;}
  ++installed;
 }
 POINT p={};if(GetCursorPos(&p))updateRefresh(p);
 trace.resume();
 enabled=true;
 stats=Metrics();stats.start=now();nextTick=stats.start+refreshInterval;auditAt=stats.start+.55;
 trace.line("READY id=%u installed=%d hz=%.2f repeatSets=0",trials,installed,refreshHz);
 trace.flushSoon();tooltip();return true;
}
void failTrial(){
 trace.line("ABORT id=%u",trials);
 pauseFX();
 MessageBoxW(win,L"实验已停止并尝试还原系统指针。请检查日志和当前的系统光标设置。",title,MB_ICONWARNING);
}
void choose(int group){
 if(!beginTrial(group))failTrial();
}
void toggle(){
 if(enabled)pauseFX();else choose(selected);
}
bool tick(double t){
 if(t>=auditAt){
  auditAt=t+.55;
  if(!trace.good()||WaitForSingleObject(guardian,0)!=WAIT_TIMEOUT)return false;
  for(int i=0;i<roleCount;i++)if(slots[i].installed&&!matches(i,true)){
   trace.line("AUDIT_FAIL role=%d",i);return false;
  }
 }
 ++stats.ticks;
 CURSORINFO ci={sizeof(ci)};
 if(!GetCursorInfo(&ci)){
  ++trace.errors;trace.line("POLL_FAIL error=%lu",GetLastError());return true;
 }
 if(updateRefresh(ci.ptScreenPos))trace.line("MONITOR refresh_hz=%.2f",refreshHz);
 int key=GetSystemMetrics(SM_SWAPBUTTON)?VK_RBUTTON:VK_LBUTTON;
 bool down=(GetAsyncKeyState(key)&0x8000)!=0;
 GUITHREADINFO gui={sizeof(gui)};
 bool moving=GetGUIThreadInfo(0,&gui)&&(gui.flags&GUI_INMOVESIZE);
 trace.poll(ci,down,moving,t);
 // The only runtime publication site. No class, title, drag, button,
 // capture or role transition can trigger an extra publication here.
 if(ci.flags!=CURSOR_SHOWING){++stats.hidden;return true;}
 int i=trace.role(ci.hCursor);
 if(i<0||!slots[i].installed){++stats.other;return true;}
 return !repeating()||install(i,false);
}

HWND findPanel(){
 if(!panelProcess)return NULL;
 HWND h=FindWindow(NULL,panelTitle);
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
void mark(const char *via){
 if(!enabled||!trace.good())return;
 ++marks[selected];trace.mark(via);tooltip();
}
void openLogs(){
 trace.flushSoon();
 if((INT_PTR)ShellExecuteW(win,L"open",trace.folder,NULL,NULL,SW_SHOWNORMAL)<=32)
  MessageBoxW(win,trace.folder,L"实验日志文件夹",MB_OK|MB_ICONINFORMATION);
}
int status(int id){
 switch(id){
  case 0:return selected|(enabled?8:0)|(hot?16:0)|(trace.hotkey?32:0)|(shortcuts<<6)|(trace.good()?1024:0);
  case 1:return trace.sets;
  case 2:return (int)refreshHz;
  case 3:return marks[selected];
  case 4:return observation[1]|(observation[2]<<4)|(observation[3]<<8)|(observation[4]<<12);
  case 5:return trace.moves;
  default:return -1;
 }
}
int command(int id,int value=0){
 if(id>=1&&id<=4)choose(id);
 else if(id==5)toggle();
 else if(id==6)mark("panel");
 else if(id==7)openLogs();
 else if(id==8){
  // The panel names the group it displayed, even if a global shortcut
  // selected another group immediately before this message arrived.
  int i=value>>4,o=value&15;
  if(i<1||i>4||((o&1)&&o!=1))return -1;
  observation[i]=o;
  trace.line("VERDICT group=A%d clear=%d noFlicker=%d press=%d drag=%d release=%d A1=%d A2=%d A3=%d A4=%d",
             i,int(!o),int(o==1),int((o&2)!=0),int((o&4)!=0),int((o&8)!=0),
             observation[1],observation[2],observation[3],observation[4]);
  trace.flushSoon();
 }else if(id==9)PostMessage(win,WM_CLOSE,0,0);
 else return -1;
 return status(0);
}
void showMenu(){
 if(menu)return;
 menu=true;
 HMENU m=CreatePopupMenu();
 AppendMenu(m,MF_STRING|MF_GRAYED,0,L"Waterdrop  ·  5.34_Lab");
 AppendMenu(m,MF_STRING,10,L"打开光标实验室");SetMenuDefaultItem(m,10,FALSE);
 AppendMenu(m,MF_SEPARATOR,0,NULL);
 for(int i=1;i<=4;++i)AppendMenu(m,MF_STRING,i,labels[i]);
 CheckMenuRadioItem(m,1,4,selected,MF_BYCOMMAND);
 AppendMenu(m,MF_SEPARATOR,0,NULL);
 AppendMenu(m,MF_STRING,5,enabled?L"暂停并还原指针":L"继续当前组");
 AppendMenu(m,MF_STRING|(enabled?0:MF_GRAYED),6,L"标记刚才的闪烁");
 AppendMenu(m,MF_STRING,7,L"打开实验日志");
 AppendMenu(m,MF_STRING,9,L"退出并还原");
 POINT p={};GetCursorPos(&p);SetForegroundWindow(win);
 int r=TrackPopupMenu(m,TPM_RETURNCMD|TPM_NONOTIFY|TPM_RIGHTBUTTON,p.x,p.y,0,win,NULL);
 PostMessage(win,WM_NULL,0,0);DestroyMenu(m);menu=false;
 if(r==10)settingsPanel();
 else if(r)command(r);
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
  case labGet:return status(int(w));
  case labSet:return command(int(w),int(l));
  case openPanel:settingsPanel();return 0;
  case WM_INPUT:{
   RAWINPUT in;UINT bytes=sizeof(in);
   if(enabled&&GetRawInputData((HRAWINPUT)l,RID_INPUT,&in,&bytes,sizeof(RAWINPUTHEADER))==sizeof(in)&&in.header.dwType==RIM_TYPEMOUSE){
    bool swapped=GetSystemMetrics(SM_SWAPBUTTON)!=0;
    if(in.data.mouse.usButtonFlags&(swapped?RI_MOUSE_RIGHT_BUTTON_DOWN:RI_MOUSE_LEFT_BUTTON_DOWN))trace.raw(true);
    if(in.data.mouse.usButtonFlags&(swapped?RI_MOUSE_RIGHT_BUTTON_UP:RI_MOUSE_LEFT_BUTTON_UP))trace.raw(false);
   }
   break;
  }
  case WM_DISPLAYCHANGE:case WM_SETTINGCHANGE:
   trace.line("ENVIRONMENT_CHANGE msg=%u resourceUnchanged=1",msg);refreshMonitor=NULL;break;
  case WM_HOTKEY:
   if(w==1&&hot)toggle();
   else if(w==CursorTrace::MarkKey&&trace.hotkey)mark("hotkey");
   else if(w>=11&&w<=14)choose(int(w)-10);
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
   for(int i=0;i<4;++i)if(shortcuts&(1<<i))UnregisterHotKey(h,11+i);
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
    // Share the production mutex. Hand off instead of running two writers.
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
 DWORD pathLength=GetModuleFileNameW(NULL,settings,MAX_PATH);
 if(!pathLength||pathLength>=MAX_PATH-6)settings[0]=0;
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
 hot=RegisterHotKey(win,1,MOD_CONTROL|MOD_ALT|MOD_NOREPEAT,VK_F9)!=FALSE;
 for(int i=0;i<4;++i)
  if(RegisterHotKey(win,11+i,MOD_CONTROL|MOD_ALT|MOD_NOREPEAT,'1'+i))shortcuts|=1<<i;
 RAWINPUTDEVICE mouse={1,2,RIDEV_INPUTSINK,win};
 RegisterRawInputDevices(&mouse,1,sizeof(mouse));
 if(!startGuard()){
  DestroyWindow(win);MessageBoxW(NULL,L"启动失败：无法建立系统指针恢复守护进程。请检查安全软件拦截，并重新尝试。",title,MB_ICONWARNING);return 5;
 }
 if(!trace.start(win)){
  DestroyWindow(win);MessageBoxW(NULL,L"无法创建诊断日志，请将诊断版文件夹放在可写目录中。",title,MB_ICONWARNING);return 8;
 }
 trace.line("KEYS pause=%d modeMask=%d",int(hot),shortcuts);
 if(!prepare()||!beginTrial(1)){
  DestroyWindow(win);MessageBoxW(NULL,L"无法初始化光标实验。已尝试还原系统指针，请查看日志。",title,MB_ICONWARNING);return 5;
 }
 if(!quiet)PostMessage(win,openPanel,0,0);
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
 while(!done){
  for(int limit=0;limit<80&&PeekMessage(&msg,NULL,0,0,PM_REMOVE);limit++){
   if(msg.message==WM_QUIT){done=true;break;}
   TranslateMessage(&msg);DispatchMessage(&msg);
  }
  if(done)break;
  if(!enabled){MsgWaitForMultipleObjectsEx(0,NULL,INFINITE,QS_ALLINPUT,MWMO_INPUTAVAILABLE);continue;}
  double t=now();
  if(t>=nextTick){
   if(!tick(t)){failTrial();continue;}
   double after=now();
   // Every group polls on the same absolute grid. Never replay missed
   // periods as a burst of calls, even if the cursor API stalls.
   nextTick+=refreshInterval;
   if(nextTick<=after){
    unsigned missed=1+(unsigned)floor((after-nextTick)/refreshInterval);
    nextTick+=missed*refreshInterval;stats.missed+=missed;
   }
   stats.report(after);
  }
  double remain=nextTick-now();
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
