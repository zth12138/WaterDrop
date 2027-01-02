// An ANI-only experiment. The only installs are setup, explicit group
// selection and resume. Normal event handling is completely read-only.
#include "../../shape.h"
#include "ani.h"
const wchar_t *cls=L"Waterdrop.Inverted.Cursor.1",*title=L"Waterdrop ANI Lab";
const UINT tray=WM_APP+13;
const UINT_PTR trayRetryTimer=1;
int trayRetries=0;
HWND win;
NOTIFYICONDATAW ni={};
UINT restartMsg;
HINSTANCE app;
HANDLE guardian=NULL,panelProcess=NULL;
const UINT labGet=WM_APP+200,labSet=WM_APP+201,openPanel=WM_APP+42;
const wchar_t *panelTitle=L"Waterdrop · ANI 实验室";
wchar_t settings[MAX_PATH]={}; // Executable path used only to locate logs.
bool enabled=false,hot=false,menu=false;
const UINT panelEvent=WM_APP+202;
HANDLE dormant=NULL;
int selected=controlGroup,shortcuts=0,observation[groupCount]={};
unsigned marks[groupCount]={},trials=0;
const int selectGroup=20,groupMenuBase=100;
bool available(int id){return validGroup(id)&&resources[id-firstGroup].allowed;}
bool dxgiWanted=false;
const int widthPx=36;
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
 bool installed,unverified;
 DWORD hx,hy,side;
};
Slot slots[roleCount]={};
#include "trace.h"
#include "pointer_probe.h"

struct Geometry {
 DWORD x=0,y=0;
 int side=0;
 bool read(HCURSOR h){
  ICONINFO info={};
  if(!h||!GetIconInfo(h,&info))return false;
  BITMAP bm={};
  if(info.hbmMask)GetObject(info.hbmMask,sizeof(bm),&bm);
  if(info.hbmMask)DeleteObject(info.hbmMask);
  if(info.hbmColor)DeleteObject(info.hbmColor);
  x=info.xHotspot;y=info.yHotspot;side=bm.bmWidth;
  return info.hbmColor&&side>0&&side==bm.bmHeight;
 }
};
bool matches(int i,bool exact){
 Geometry g;
 if(!g.read(LoadCursor(NULL,MAKEINTRESOURCE(roleId[i]))))return false;
 if(exact)return int(slots[i].side)==g.side&&slots[i].hx==g.x&&slots[i].hy==g.y;
 // Crash recovery only, while the parent was holding the slots.
 for(const auto &v:plan)
  if(g.side==v.side&&g.x==DWORD(v.side/2)&&g.y==DWORD(v.side/2))return true;
 return false;
}
bool restoreRole(int i,HCURSOR original,bool exact){
 // A successful install can be decoded at a different size. If its very
 // first readback fails, roll back that write using the original snapshot.
 if(!(exact&&slots[i].unverified)&&!matches(i,exact))return true;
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
 if(!ok)ok=SystemParametersInfoW(SPI_SETCURSORS,0,NULL,0)!=FALSE;
 if(ok&&dormant)SetEvent(dormant);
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
 wsprintfW(name,L"Local\\Waterdrop.LabReleased.%lu",pid);
 HANDLE released=OpenEvent(SYNCHRONIZE,FALSE,name);
 if(!ready||!released)return 3;
 for(int i=0;i<roleCount;i++){
  HCURSOR h=LoadCursor(NULL,MAKEINTRESOURCE(roleId[i]));
  if(!h&&(i==10||i==11))continue;
  old[i]=h?CopyIcon(h):NULL;
  if(!old[i]){for(int j=0;j<i;j++)if(old[j])DestroyCursor(old[j]);CloseHandle(ready);CloseHandle(parent);return 3;}
 }
 SetEvent(ready);CloseHandle(ready);
 WaitForSingleObject(parent,INFINITE);
 bool ok=true;
 bool recover=WaitForSingleObject(released,0)!=WAIT_OBJECT_0;
 CloseHandle(released);
 for(int i=roleCount-1;i>=0;--i){
  if(old[i]){if(recover&&!restoreRole(i,old[i],false))ok=false;DestroyCursor(old[i]);}
 }
 if(!ok)SystemParametersInfoW(SPI_SETCURSORS,0,NULL,0);
 CloseHandle(parent);return 0;
}
bool startGuard(){
 wchar_t name[80],exe[MAX_PATH],cmd[MAX_PATH+100];
 DWORD n=GetModuleFileName(NULL,exe,MAX_PATH);if(!n||n>=MAX_PATH-1)return false;
 wsprintfW(name,L"Local\\Waterdrop.Ready.%lu",GetCurrentProcessId());
 HANDLE ready=CreateEvent(NULL,TRUE,FALSE,name);
 wsprintfW(name,L"Local\\Waterdrop.LabReleased.%lu",GetCurrentProcessId());
 dormant=CreateEvent(NULL,TRUE,TRUE,name);
 if(!ready||!dormant){
  if(ready)CloseHandle(ready);
  return false;
 }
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
                 plan[selected-firstGroup].label,enabled?L"进行中":L"已暂停",marks[selected-firstGroup]);
 Shell_NotifyIcon(NIM_MODIFY,&ni);
}


// Reject resized or misaligned decodes before touching the shared slots.
// DXGI and the user's observations describe the eventual presentation.
bool prepare(){
 static Draw draw;
 static Mask image;
 draw.invert=false;draw.keyline=true;draw.rawMask=false;draw.bounce=0;
 draw.render(Motion(),image,widthPx,false,false);
 int ink=0;
 for(int k=0;k<N*N;++k)if(image.b[k]>>24)++ink;
 if(!ink||image.hx!=N/2||image.hy!=N/2)return false;
 for(int k=0;k<groupCount;++k){
  Ani &r=resources[k];const Variant &v=plan[k];
  bool encoded=r.build(image,v);
  SetLastError(0);
  HCURSOR h=encoded?r.create():NULL;
  DWORD error=h?0:GetLastError();
  Geometry g;
  r.allowed=g.read(h)&&g.side==r.side&&g.x==DWORD(r.hx)&&g.y==DWORD(r.hy);
  if(h)DestroyCursor(h);
  trace.line("RESOURCE group=A%d frames=2 steps=2 jiffies=%d seq=[0,1] raster=%d canvas=%d inset=%d hx=%d hy=%d ink=%d bytes=%u accepted=%d loaded=%d,%lu,%lu error=%lu",
    firstGroup+k,jiffies,widthPx,r.side,(r.side-N)/2,r.hx,r.hy,
    ink,unsigned(r.bytes.size()),int(r.allowed),g.side,g.x,g.y,error);
 }
 for(int i=firstGroup;i<=lastGroup;++i)if(available(i))return true;
 return false;
}
struct Metrics {
 unsigned ticks=0,missed=0,hidden=0,other=0;
 double start=0.;
 void report(double t,bool force=false){
  if(!force&&t-start<1.)return;
  trace.line("STATS ms=%.1f ticks=%u missed=%u hidden=%u other=%u repeatSets=%u",
             (t-start)*1000.,ticks,missed,hidden,other,trace.sets);
  *this=Metrics();start=t;
 }
} stats;
double nextTick=0.,auditAt=0.;
double lastSetUs=0.;
bool install(int i){
 Slot &r=slots[i];
 const Ani &res=resources[selected-firstGroup];
 HCURSOR h=res.create();
 if(!h){trace.line("CREATE_FAIL role=%d error=%lu",i,GetLastError());return false;}
 double begin=now();
 BOOL ok=SetSystemCursor(h,roleId[i]);
 DWORD error=ok?0:GetLastError();
 double end=now();lastSetUs=(end-begin)*1.e6;
 if(trace.active)++trace.sets;
 trace.line("SET phase=%s role=%d format=ANI ok=%d error=%lu cost_us=%.0f",trace.active?"repeat":"preload",
    i,int(ok),error,lastSetUs);
 if(!ok){++trace.failed;DestroyCursor(h);return false;}
 r.installed=r.unverified=true;r.side=res.side;r.hx=res.hx;r.hy=res.hy;
 trace.installedAt[i]=end;return true;
}
void endTrial(){
 if(!enabled)return;
 stats.report(now(),true);
 trace.pause();enabled=false;
}
void pauseFX(){
 endTrial();
 releaseAll();probe.stop();
 if(win&&IsWindow(win))tooltip();
}
bool beginTrial(int group){
 if(!available(group))return false;
 if(enabled&&selected==group)return true;
 if(!guardian||WaitForSingleObject(guardian,0)!=WAIT_TIMEOUT||!trace.good())return false;
 bool switching=enabled;
 endTrial();
 selected=group;
 InterlockedExchange(&trace.group,group);
 trace.sets=trace.moves=trace.moveStartSets=0;
 trace.line("TRIAL_BEGIN id=%u format=ANI repeat=0 dxgi=%d canvas=%d",++trials,int(dxgiWanted),plan[group-firstGroup].side);
 if(!switching){
  // Complete the snapshot before installing the first role.
  for(int i=0;i<roleCount;i++){
   Slot &r=slots[i];r.handle=LoadCursor(NULL,MAKEINTRESOURCE(roleId[i]));
   if(!r.handle&&i>=10)continue;
   if(!r.handle||!(r.original=CopyIcon(r.handle)))return false;
  }
 }
 ResetEvent(dormant);
 int installed=0;
 double installAt=now(),setTotal=0.;
 for(int i=0;i<roleCount;i++){
  Slot &r=slots[i];
  if(!r.handle)continue;
  if(r.installed&&!matches(i,true))return false;
  if(!install(i)){
   if(i<10||r.installed)return false;
   trace.line("UNSUPPORTED role=%d",i);
   r.handle=NULL;continue;
  }
  if(!matches(i,true)){trace.line("VERIFY_FAIL role=%d",i);return false;}
  r.unverified=false;
  setTotal+=lastSetUs;
  ++installed;
 }
 double preloadMs=(now()-installAt)*1.e3;
 POINT p={};if(GetCursorPos(&p))updateRefresh(p);
 trace.resume();
 enabled=true;
 if(dxgiWanted&&!probe.worker)probe.start();
 stats=Metrics();stats.start=now();nextTick=stats.start+refreshInterval;auditAt=stats.start+.55;
 trace.line("READY id=%u installed=%d hz=%.2f repeatSets=0 preload_ms=%.3f set_ms=%.3f",trials,installed,refreshHz,preloadMs,setTotal*.001);
 trace.flushSoon();tooltip();return true;
}
void failTrial(){
 trace.line("ABORT id=%u",trials);
 pauseFX();
 MessageBoxW(win,L"实验已停止并尝试还原系统指针。请检查日志和当前的系统光标设置。",title,MB_ICONWARNING);
}
void choose(int group){
 if(!available(group))return;
 int previous=selected;
 bool hadTrial=enabled;
 if(beginTrial(group))return;
 trace.line("GROUP_REJECTED group=A%d restorePrevious=%d",group,int(hadTrial));
 resources[group-firstGroup].allowed=false;
 pauseFX();
 if(hadTrial&&previous!=group&&beginTrial(previous))return;
 if(previous!=group&&available(previous))selected=previous;
 else for(int i=firstGroup;i<=lastGroup;i++)if(available(i)){selected=i;break;}
 failTrial();
}
// An unsupported canvas must not prevent trying another group.
bool startExperiment(){
 if(!prepare())return false;
 for(int n=-1;n<groupCount;++n){
  int group=n<0?controlGroup:firstGroup+n;
  if((n>=0&&group==controlGroup)||!available(group))continue;
  if(beginTrial(group))return true;
  trace.line("START_GROUP_REJECTED group=A%d",group);
  resources[group-firstGroup].allowed=false;
  pauseFX();
 }
 return false;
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
 trace.sampleTravel(ci.ptScreenPos);
 trace.poll(ci,down,moving,t);
 if(ci.flags!=CURSOR_SHOWING)++stats.hidden;
 else if(trace.role(ci.hCursor)<0)++stats.other;
 return true;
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
 ++marks[selected-firstGroup];trace.mark(via);tooltip();
}
void openLogs(){
 trace.flushSoon();
 if((INT_PTR)ShellExecuteW(win,L"open",trace.folder,NULL,NULL,SW_SHOWNORMAL)<=32)
  MessageBoxW(win,trace.folder,L"实验日志文件夹",MB_OK|MB_ICONINFORMATION);
}
int status(int id){
 switch(id){
  case 0:{
   int mask=0;
   for(int j=0;j<groupCount;++j)if(resources[j].allowed)mask|=1<<j;
   // Send the index in bits 0..3. A16 and A17 would overlap the enabled bit.
   return (selected-firstGroup)|(enabled?16:0)|(hot?32:0)|(trace.hotkey?64:0)|(shortcuts<<7)|
          (trace.good()?4096:0)|(mask<<13);
  }
  case 1:return trace.sets;
  case 2:return (int)refreshHz;
  case 3:return marks[selected-firstGroup];
  case 4:{
   return observation[0]|(observation[1]<<8);
  }
  case 7:{
   return observation[2]|(observation[3]<<8);
  }
  case 5:return trace.moves;
  case 6:return dxgiWanted&&!enabled?5:probe.status();
  default:return -1;
 }
}
int command(int id,int value=0){
 if(id==selectGroup)choose(value);
 else if(id==11)toggle();
 else if(id==12)mark("panel");
 else if(id==13)openLogs();
 else if(id==14){
  int i=value>>8,o=value&255;
  if(!available(i)||((o&1)&&(o&30))||((o&32)&&(o&192)))return -1;
  observation[i-firstGroup]=o;
   trace.line("VERDICT group=A%d flickerRecorded=%d none=%d press=%d start=%d moving=%d release=%d appearanceRecorded=%d normal=%d larger=%d blurry=%d A14=%d A15=%d A16=%d A17=%d dxgiStatus=%d trialMoves=%u",
      i,int((o&31)!=0),o&1,(o>>1)&1,(o>>2)&1,(o>>3)&1,(o>>4)&1,
      int((o&224)!=0),(o>>5)&1,(o>>6)&1,(o>>7)&1,
       observation[0],observation[1],observation[2],observation[3],probe.status(),trace.moves);
  trace.flushSoon();
 }else if(id==15)PostMessage(win,WM_CLOSE,0,0);
 else if(id==16){
  dxgiWanted=!dxgiWanted;
  trace.line("DXGI_OPT_IN enabled=%d",int(dxgiWanted));
  if(dxgiWanted&&enabled)probe.start();else probe.stop();
 }else return -1;
 return status(0);
}
void showMenu(){
 if(menu)return;
 menu=true;
 HMENU m=CreatePopupMenu();
 AppendMenu(m,MF_STRING|MF_GRAYED,0,L"Waterdrop  ·  5.37_ANI_Lab");
 AppendMenu(m,MF_STRING,10,L"打开光标实验室");SetMenuDefaultItem(m,10,FALSE);
 AppendMenu(m,MF_SEPARATOR,0,NULL);
 for(int i=0;i<groupCount;++i)AppendMenu(m,MF_STRING|(resources[i].allowed?0:MF_GRAYED),groupMenuBase+i,plan[i].label);
 CheckMenuRadioItem(m,groupMenuBase,groupMenuBase+groupCount-1,groupMenuBase+selected-firstGroup,MF_BYCOMMAND);
 AppendMenu(m,MF_SEPARATOR,0,NULL);
 AppendMenu(m,MF_STRING,11,enabled?L"暂停并还原指针":L"继续当前组");
 AppendMenu(m,MF_STRING|(enabled?0:MF_GRAYED),12,L"标记刚才的闪烁");
 AppendMenu(m,MF_STRING,13,L"打开实验日志");
 AppendMenu(m,MF_STRING,15,L"退出并还原");
 POINT p={};GetCursorPos(&p);SetForegroundWindow(win);
 int r=TrackPopupMenu(m,TPM_RETURNCMD|TPM_NONOTIFY|TPM_RIGHTBUTTON,p.x,p.y,0,win,NULL);
 PostMessage(win,WM_NULL,0,0);DestroyMenu(m);menu=false;
 if(r>=groupMenuBase&&r<groupMenuBase+groupCount)choose(firstGroup+r-groupMenuBase);
 else if(r==10)settingsPanel();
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
  case panelEvent:trace.panelEvent(int(w),DWORD(l));return 0;
  case openPanel:settingsPanel();return 0;
  case WM_INPUT:{
   RAWINPUT in;UINT bytes=sizeof(in);
   if(enabled&&GetRawInputData((HRAWINPUT)l,RID_INPUT,&in,&bytes,sizeof(RAWINPUTHEADER))==sizeof(in)&&in.header.dwType==RIM_TYPEMOUSE){
    if(trace.measuring&&!trace.thresholdAt){POINT p={};if(GetCursorPos(&p))trace.sampleTravel(p);}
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
   else if(w>=11&&w<11+groupCount)choose(firstGroup+int(w)-11);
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
   for(int i=0;i<groupCount;++i)if(shortcuts&(1<<i))UnregisterHotKey(h,11+i);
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
 for(int i=0;i<groupCount;++i)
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
 if(!startExperiment()){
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
 if(dormant)CloseHandle(dormant);
 return 0;
}
