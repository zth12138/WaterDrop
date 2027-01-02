#pragma once
#include <cstdarg>

// Local event log. The extra reader observes changes during a blocking USER32
// call. It never alters the cursor or records pointer coordinates.
struct CursorTrace {
 enum { MarkKey=2, Capacity=128*1024, MaxBytes=12*1024*1024 };
 HWND owner=NULL;
 HWINEVENTHOOK hooks[3]={};
 bool hotkey=false,active=false,down=false,move=false;
 volatile LONG group=0;
 unsigned moves=0,moveStartSets=0;
 double buttonAt=0,travelAt=0,thresholdAt=0,moveAt=0;
 POINT originPt={};
 bool measuring=false;
 int dragX=4,dragY=4;
 unsigned presses=0;
 unsigned markers=0,gestures=0,sets=0,failed=0,initialSets=0;
 unsigned polls=0,hidden=0,suppressed=0,unknown=0,errors=0;
 int lastRole=-9,lastFlags=-9;
 double origin=0,started=0,until=0,heartbeat=0,lastTick=0,maxGap=0;
 double installedAt[roleCount]={};
 HCURSOR lastHandle=NULL;
 wchar_t folder[MAX_PATH]={},path[MAX_PATH]={};
 HANDLE file=INVALID_HANDLE_VALUE,thread=NULL,wake=NULL,quit=NULL;
 CRITICAL_SECTION lock;
 char buffers[2][Capacity];
 int writing=0,used=0;
 unsigned dropped=0,part=1;
 DWORD bytes=0;
 volatile LONG failedIO=0,observeUntil=0,forceFlush=0;
 PVOID volatile known[roleCount]={};

 static void CALLBACK eventProc(HWINEVENTHOOK,DWORD,HWND,LONG,LONG,DWORD,DWORD);
 static DWORD WINAPI worker(LPVOID p){return static_cast<CursorTrace*>(p)->run();}
 bool good(){return thread&&InterlockedCompareExchange(&failedIO,0,0)==0;}
 bool detailed()const{return active&&(down||move||now()<until);}
 void line(const char *format,...){
  if(!good())return;
  char text[512];
  int prefix=snprintf(text,sizeof(text),"%.3f\tA%ld\t",(now()-origin)*1000.,InterlockedCompareExchange(&group,0,0));
  va_list args;va_start(args,format);
  int n=vsnprintf(text+prefix,sizeof(text)-prefix-2,format,args);
  va_end(args);
  if(n<0||n>=(int)sizeof(text)-prefix-2)return;
  n+=prefix;text[n++]='\r';text[n++]='\n';
  EnterCriticalSection(&lock);
  if(used+n<=Capacity){memcpy(buffers[writing]+used,text,n);used+=n;}
  else ++dropped;
  LeaveCriticalSection(&lock);
 }
 bool openFile(const wchar_t *base){
  if(!base||!*base||lstrlenW(base)>MAX_PATH-76)return false;
  lstrcpyW(folder,base);
  if(!CreateDirectoryW(folder,NULL)&&GetLastError()!=ERROR_ALREADY_EXISTS)return false;
  SYSTEMTIME st;GetLocalTime(&st);
  wsprintfW(path,L"%s\\Waterdrop-%04d%02d%02d-%02d%02d%02d-%03d-%lu.log",folder,
    st.wYear,st.wMonth,st.wDay,st.wHour,st.wMinute,st.wSecond,st.wMilliseconds,GetCurrentProcessId());
  file=CreateFileW(path,GENERIC_WRITE,FILE_SHARE_READ,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
  return file!=INVALID_HANDLE_VALUE;
 }
 bool writeBlock(const char *data,DWORD len){
  DWORD out=0;
  if(!WriteFile(file,data,len,&out,NULL)||out!=len)return false;
  bytes+=len;return true;
 }
 void drain(){
  if(!good())return;
  EnterCriticalSection(&lock);
  int n=used,read=writing;unsigned lost=dropped;
  writing=1-writing;used=0;dropped=0;
  LeaveCriticalSection(&lock);
  if(!n&&!lost)return;
  bool ok=true;
  if(bytes+n>MaxBytes){
   // Two files per session. Rotate only files created by this process.
   wchar_t previous[MAX_PATH];lstrcpyW(previous,path);lstrcatW(previous,L".prev");
   CloseHandle(file);file=INVALID_HANDLE_VALUE;
   ok=MoveFileExW(path,previous,MOVEFILE_REPLACE_EXISTING)!=FALSE;
   if(ok)file=CreateFileW(path,GENERIC_WRITE,FILE_SHARE_READ,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
   ok=ok&&file!=INVALID_HANDLE_VALUE;bytes=0;
   char header[100];
   int len=snprintf(header,sizeof(header),"# Waterdrop 5.37_ANI_Lab continued part=%u elapsed_ms\r\n",++part);
   if(ok)ok=writeBlock(header,len);
  }
  if(ok&&lost){
   char note[96];int len=snprintf(note,sizeof(note),"# QUEUE_OVERFLOW dropped=%u\r\n",lost);
   ok=writeBlock(note,len);
  }
  if(ok&&n)ok=writeBlock(buffers[read],n);
  if(!ok)InterlockedExchange(&failedIO,1);
 }
 void watch(bool immediate=false){
  if(!active||!good())return;
  until=now()+.85;
  InterlockedExchange(&observeUntil,LONG(GetTickCount()+850));
  if(immediate)SetEvent(wake);
 }
 void flushSoon(){
  if(good()){InterlockedExchange(&forceFlush,1);SetEvent(wake);}
 }
 int role(HCURSOR h){
  if(!h)return -2;
  for(int i=0;i<roleCount;i++)if(InterlockedCompareExchangePointer(&known[i],NULL,NULL)==h)return i;
  return -1;
 }
 // Independent sampling continues even during a long main-thread call.
 // Only changes and a periodic timing summary are written, never position.
 DWORD run(){
  typedef HANDLE (WINAPI *TimerFn)(LPSECURITY_ATTRIBUTES,LPCWSTR,DWORD,DWORD);
  TimerFn makeTimer=(TimerFn)GetProcAddress(GetModuleHandleW(L"kernel32.dll"),"CreateWaitableTimerExW");
  HANDLE timer=makeTimer?makeTimer(NULL,NULL,2,TIMER_ALL_ACCESS):NULL;
  HANDLE events[]={quit,wake,timer};
  double last=0,report=0,maxDelay=0,drainAt=0;
  int flags=-9,r=-9;
  HCURSOR handle=NULL;
  unsigned n=0,off=0,other=0,bad=0;
  for(;;){
   LONG deadline=InterlockedCompareExchange(&observeUntil,0,0);
   bool observe=deadline!=0&&LONG(DWORD(deadline)-GetTickCount())>0;
   double t=now();
   if(observe){
    if(!n)report=t+.5;
    double gap=last?(t-last)*1000.:0;last=t;maxDelay=max(maxDelay,gap);
    CURSORINFO ci={sizeof(ci)};
    BOOL ok=GetCursorInfo(&ci);DWORD err=ok?0:GetLastError();
    int f=ok?int(ci.flags):-1;
    ++n;
    if(!ok)++bad;
    else if(!(f&CURSOR_SHOWING))++off;
    if(f!=flags||ci.hCursor!=handle){
     r=ok?role(ci.hCursor):-3;
     line("PROBE flags=%d role=%d handleChanged=%d error=%lu gap_ms=%.3f",f,r,int(ci.hCursor!=handle),err,gap);
     flags=f;handle=ci.hCursor;
    }
    if(ok&&r<0)++other;
   }
   if(n&&(!observe||t>=report)){
    line("PROBE_STATS polls=%u notShowing=%u unknownOrNull=%u errors=%u maxGap_ms=%.3f",n,off,other,bad,maxDelay);
    n=off=other=bad=0;maxDelay=0;
   }
   if(!observe){last=0;flags=-9;handle=NULL;}
   bool force=InterlockedExchange(&forceFlush,0)!=0;
   if(force||t>=drainAt){drain();drainAt=t+.25;}
   DWORD wait=observe?2:125,count=2;
   if(observe&&timer){
    LARGE_INTEGER when;when.QuadPart=-20000;
    if(SetWaitableTimer(timer,&when,0,NULL,NULL,FALSE)){count=3;wait=20;}
   }
   DWORD result=WaitForMultipleObjects(count,events,FALSE,wait);
   if(result==WAIT_OBJECT_0||result==WAIT_FAILED)break;
  }
  if(timer)CloseHandle(timer);
  drain();
  return 0;
 }
 bool start(HWND h){
  owner=h;origin=now();
  wchar_t dir[MAX_PATH]={};
  if(settings[0]){
   lstrcpynW(dir,settings,MAX_PATH);
   wchar_t *end=wcsrchr(dir,L'\\');if(end)lstrcpyW(end+1,L"logs");
  }
  if(!openFile(dir)){
   DWORD len=GetTempPathW(MAX_PATH,dir);
   if(!len||len>=MAX_PATH-25)return false;
   lstrcatW(dir,L"Waterdrop-ANI-Lab-537");
   if(!openFile(dir))return false;
  }
  InitializeCriticalSection(&lock);
  wake=CreateEvent(NULL,FALSE,FALSE,NULL);quit=CreateEvent(NULL,TRUE,FALSE,NULL);
  if(wake&&quit)thread=CreateThread(NULL,0,worker,this,0,NULL);
  if(!thread){
   if(wake)CloseHandle(wake);
   if(quit)CloseHandle(quit);
   CloseHandle(file);file=INVALID_HANDLE_VALUE;DeleteCriticalSection(&lock);return false;
  }
  hotkey=RegisterHotKey(owner,MarkKey,MOD_CONTROL|MOD_ALT|MOD_NOREPEAT,VK_F10)!=FALSE;
  hooks[0]=SetWinEventHook(EVENT_SYSTEM_CAPTURESTART,EVENT_SYSTEM_MOVESIZEEND,NULL,eventProc,0,0,WINEVENT_OUTOFCONTEXT);
  hooks[1]=SetWinEventHook(EVENT_OBJECT_SHOW,EVENT_OBJECT_HIDE,NULL,eventProc,0,0,WINEVENT_OUTOFCONTEXT);
  hooks[2]=SetWinEventHook(EVENT_OBJECT_NAMECHANGE,EVENT_OBJECT_NAMECHANGE,NULL,eventProc,0,0,WINEVENT_OUTOFCONTEXT);
  line("START Waterdrop 5.37_ANI_Lab elapsed_ms QPC A14=192 A15=240 A16=248 A17=256 frames=2 seq=[0,1] raster=36");
  line("LEGEND flags=0:hidden,1:showing,2:suppressed,-1:error role=-3:error,-2:null,-1:other,0:arrow,1:text,2:nwse,3:nesw,4:we,5:ns,6:move,7:wait,8:starting,9:cross,10:pen,11:hand");
  line("SOURCES captureMoveHook=%d cursorShowHideHook=%d cursorChangeHook=%d markHotkey=%d probeTarget_ms=2",
       int(hooks[0]!=NULL),int(hooks[1]!=NULL),int(hooks[2]!=NULL),int(hotkey));
  flushSoon();return true;
 }
 void stop(){
  if(!thread)return;
  active=false;
  for(auto &hook:hooks)if(hook){UnhookWinEvent(hook);hook=NULL;}
  if(hotkey)UnregisterHotKey(owner,MarkKey);
  line("STOP gestures=%u marks=%u trialRepeats=%u failures=%u",gestures,markers,sets,failed);
  SetEvent(quit);WaitForSingleObject(thread,INFINITE);CloseHandle(thread);thread=NULL;
  CloseHandle(wake);CloseHandle(quit);
  if(file!=INVALID_HANDLE_VALUE)CloseHandle(file);
  DeleteCriticalSection(&lock);
 }
 void resume(){
  if(!good())return;
  for(int i=0;i<roleCount;i++)(void)InterlockedExchangePointer(&known[i],slots[i].handle);
  lastTick=0;lastFlags=lastRole=-9;lastHandle=NULL;
  measuring=false;buttonAt=travelAt=thresholdAt=moveAt=0.;
  active=true;
 }
 void pause(){
  if(!active)return;
  if(down)endGesture("interrupted");
  active=move=measuring=false;until=0;
  InterlockedExchange(&observeUntil,0);
  line("TRIAL_END repeatSets=%u",sets);flushSoon();
 }
 void mark(const char *source){
  if(!good()||!active)return;
  watch(true);
  line("MARK id=%u via=%s gesture=%u lastMove=%u held=%d moving=%d flags=%d role=%d slotAge_ms=%.3f repeatSets=%u",
       ++markers,source,gestures,moves,int(down),int(move),lastFlags,lastRole,slotAge(lastRole),sets);
  flushSoon();
 }
 double sincePress()const{return buttonAt?(now()-buttonAt)*1000.:-1.;}
 void sampleTravel(POINT p){
  if(!measuring||thresholdAt)return;
  int dx=abs(p.x-originPt.x),dy=abs(p.y-originPt.y);
  if(!travelAt&&(dx||dy)){
   travelAt=now();
   line("FIRST_MOTION primary=%u elapsed_ms=%.3f",presses,(travelAt-buttonAt)*1.e3);
  }
  // The control can use its own threshold. This is only the system metric,
  // not evidence that the application entered a move loop.
  if(dx>=dragX||dy>=dragY){
   thresholdAt=now();
   line("DRAG_METRIC primary=%u elapsed_ms=%.3f",presses,(thresholdAt-buttonAt)*1.e3);
  }
 }
 void raw(bool pressed){
  if(!active)return;
  if(pressed){
   ++presses;buttonAt=now();travelAt=thresholdAt=moveAt=0.;
   dragX=max(1,GetSystemMetrics(SM_CXDRAG));dragY=max(1,GetSystemMetrics(SM_CYDRAG));
   measuring=GetCursorPos(&originPt)!=FALSE;
  }else measuring=false;
  watch(true);
  line("PRIMARY_%s primary=%u elapsed_ms=%.3f metric=%dx%d",pressed?"DOWN":"UP",presses,sincePress(),dragX,dragY);
 }
 void panelEvent(int kind,DWORD stamp){
  if(!active||kind<0||kind>8)return;
  static const char *names[]={"WM_NCLBUTTONDOWN","WM_CAPTURECHANGED","WM_ENTERSIZEMOVE","WM_MOVING_FIRST","WM_EXITSIZEMOVE","WM_NCLBUTTONUP","WM_LBUTTONUP","WM_SETCURSOR_FIRST","WM_CANCELMODE"};
  // Same QPC clock as DXGI LastMouseUpdateTime. The panel sends the low
  // 32 bits; unsigned subtraction handles wrap during message dispatch.
  LARGE_INTEGER receipt;QueryPerformanceCounter(&receipt);
  DWORD ticks=DWORD(receipt.QuadPart)-stamp;
  double lag=double(ticks)/freq.QuadPart;
  double eventTime=(double(receipt.QuadPart-ticks)/freq.QuadPart-origin)*1.e3;
  line("PANEL %s event_ms=%.3f lag_ms=%.3f primary=%u",names[kind],eventTime,lag*1.e3,presses);
 }
 void endGesture(const char *why){
  line("END gesture=%u reason=%s duration_ms=%.2f polls=%u hidden=%u suppressed=%u unknownOrNull=%u errors=%u repeatSets=%u maxGap_ms=%.3f",
   gestures,why,(now()-started)*1000.,polls,hidden,suppressed,unknown,errors,sets-initialSets,maxGap);
  down=false;flushSoon();
 }
 double slotAge(int r)const{
  return r>=0&&r<roleCount&&installedAt[r]>0?(now()-installedAt[r])*1000.:-1.;
 }
 void poll(const CURSORINFO &ci,bool held,bool moving,double t){
  if(!active)return;
  double gap=lastTick?(t-lastTick)*1000.:0;lastTick=t;
  if(held&&!down){
   down=true;started=t;heartbeat=0;maxGap=0;polls=hidden=suppressed=unknown=errors=0;initialSets=sets;
   watch(true);
   line("BEGIN gesture=%u preGap_ms=%.3f",++gestures,gap);
   gap=0;
  }
  if(held)watch();
  if(moving!=move){move=moving;line("GUI_MOVESIZE active=%d",int(move));}
  int r=role(ci.hCursor),f=int(ci.flags);
  if(down){
   ++polls;maxGap=max(maxGap,gap);
   if(f==0)++hidden;
   if(f&2)++suppressed;
   if(r<0)++unknown;
  }
  if(f!=lastFlags||r!=lastRole||ci.hCursor!=lastHandle||(down&&(t>=heartbeat||gap>max(20.,refreshInterval*2500.)))){
   line("POLL flags=%d role=%d handleChanged=%d held=%d moving=%d gap_ms=%.3f repeatSets=%u slotAge_ms=%.3f",
     f,r,int(ci.hCursor!=lastHandle),int(held),int(moving),gap,sets,slotAge(r));
   heartbeat=t+.15;
  }
  lastRole=r;lastFlags=f;lastHandle=ci.hCursor;
  if(!held&&down){watch();endGesture("release");}
 }
} trace;

void CALLBACK CursorTrace::eventProc(HWINEVENTHOOK,DWORD event,HWND,LONG object,LONG,DWORD,DWORD stamp){
 if(!trace.active)return;
 if(event>=EVENT_OBJECT_CREATE&&object!=OBJID_CURSOR)return;
 const char *name=NULL;
 switch(event){
  case EVENT_SYSTEM_CAPTURESTART:name="CAPTURE_START";break;
  case EVENT_SYSTEM_CAPTUREEND:name="CAPTURE_END";break;
  case EVENT_SYSTEM_MOVESIZESTART:trace.moveAt=now();++trace.moves;trace.moveStartSets=trace.sets;name="MOVE_START";trace.watch(true);break;
  case EVENT_SYSTEM_MOVESIZEEND:name="MOVE_END";trace.watch(true);break;
  case EVENT_OBJECT_HIDE:name="CURSOR_HIDE";break;
  case EVENT_OBJECT_SHOW:name="CURSOR_SHOW";break;
  case EVENT_OBJECT_NAMECHANGE:name="CURSOR_CHANGE";break;
  default:return;
 }
 CURSORINFO ci={sizeof(ci)};
 bool known=GetCursorInfo(&ci)!=FALSE;
 trace.line("EVENT %s dispatchLag_ms=%lu gesture=%u lastMove=%u repeatSets=%u primary=%u sinceDown_ms=%.3f flags=%d role=%d",
            name,GetTickCount()-stamp,trace.gestures,trace.moves,trace.sets,trace.presses,trace.sincePress(),known?int(ci.flags):-1,known?trace.role(ci.hCursor):-3);
 if(event==EVENT_SYSTEM_MOVESIZEEND)
  trace.line("MOVE_END_COUNT id=%u repeatSets=%u interval_ms=%.3f",trace.moves,trace.sets-trace.moveStartSets,trace.moveAt?(now()-trace.moveAt)*1.e3:-1.);
}

