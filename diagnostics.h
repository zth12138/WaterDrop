#pragma once
#include <cstdarg>
#include <new>

// Only the main process starts the recorder. The
// recovery process must be able to restore cursors without a log or hooks.
struct CursorTrace {
 enum { Capacity=128*1024, MaxBytes=12*1024*1024 };
 HWINEVENTHOOK hooks[3]={};
 bool active=false,down=false,move=false;
 const char *gestureFormat="none";
 unsigned markers=0,gestures=0,sets=0,failed=0,initialSets=0;
 unsigned polls=0,hidden=0,suppressed=0,unknown=0,errors=0;
 int lastRole=-9,lastFlags=-9,lastVisual=-9,lastSource=-9;
 int lastColor=-1,lastReference=0;
 hdr::Probe lastProbe;
 struct GlassStats {
  double since=0.,longestTick=0.,longestSet=0.;
  unsigned ticks=0,visible=0,other=0,slow=0;
 } stats;
 int lastGlass=-1;
 double glassSince=0.;
 UINT lastWhite=0;
 double origin=0,started=0,until=0,heartbeat=0,lastTick=0,maxGap=0;
 double installedAt[roleCount]={};
 HCURSOR lastHandle=NULL;
 wchar_t folder[MAX_PATH]={},path[MAX_PATH]={};
 HANDLE file=INVALID_HANDLE_VALUE,thread=NULL,wake=NULL,quit=NULL;
 CRITICAL_SECTION lock;
 typedef char Buffer[Capacity];
 Buffer *buffers=NULL;
 int writing=0,used=0;
 unsigned dropped=0,part=1;
 DWORD bytes=0;
 volatile LONG failedIO=0,observeUntil=0,forceFlush=0;
 PVOID volatile known[roleCount]={};

 static void CALLBACK eventProc(HWINEVENTHOOK,DWORD,HWND,LONG,LONG,DWORD,DWORD);
 static DWORD WINAPI worker(LPVOID p){return static_cast<CursorTrace*>(p)->run();}
 // Buffers exist before the worker starts, and until after it joins.
 bool good(){return buffers&&InterlockedCompareExchange(&failedIO,0,0)==0;}
 bool detailed()const{return active&&(down||move||now()<until);}
 void line(const char *format,...){
  if(!good())return;
  char text[512];
  int prefix=snprintf(text,sizeof(text),"%.3f\t",(now()-origin)*1000.);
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
   int len=snprintf(header,sizeof(header),"# Waterdrop 5.59_GPT continued part=%u elapsed_ms\r\n",++part);
   if(ok)ok=writeBlock(header,len);
  }
  if(ok&&lost){
   char note[96];int len=snprintf(note,sizeof(note),"# QUEUE_OVERFLOW dropped=%u\r\n",lost);
   ok=writeBlock(note,len);
  }
  if(ok&&n)ok=writeBlock(buffers[read],n);
  if(!ok){
   InterlockedExchange(&failedIO,1);
   PostMessageW(win,traceError,0,0);
  }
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
 void config(){
  line("CONFIG material=%d smooth=%d outline=%d width=%d stretch=%d dragStretch=%d ripple=%d bounce=%d speed=%d..%d hz=%.2f format=%s motionBlur=%d returnSpeed=%d",
   material,int(smoothInvert),int(outline),chosenWidth(),int(trail),int(dragStretch),int(clickFX),int(springFX),lower,upper,refreshHz,formatName(),int(motionBlur),returnSpeed);
 }
 bool logDirectory(wchar_t *dir,bool temporary){
  if(temporary){
   DWORD len=GetTempPathW(MAX_PATH,dir);
   if(!len||len>=MAX_PATH-25)return false;
   lstrcatW(dir,L"Waterdrop-Diagnostics");
  }else{
   lstrcpynW(dir,settings,MAX_PATH);
   wchar_t *end=wcsrchr(dir,L'\\');
   if(!end)return false;
   lstrcpyW(end+1,L"logs");
  }
  return true;
 }
 bool hasFolder(){
  if(folder[0]){
   DWORD attr=GetFileAttributesW(folder);
   if(attr!=INVALID_FILE_ATTRIBUTES&&(attr&FILE_ATTRIBUTE_DIRECTORY))return true;
  }
  wchar_t dir[MAX_PATH];
  for(int i=0;i<2;i++)if(logDirectory(dir,i!=0)){
   DWORD attr=GetFileAttributesW(dir);
   if(attr!=INVALID_FILE_ATTRIBUTES&&(attr&FILE_ATTRIBUTE_DIRECTORY)){
    lstrcpyW(folder,dir);return true;
   }
  }
  return false;
 }
 bool start(){
  if(thread)return good();
  down=move=active=false;gestureFormat="none";
  markers=gestures=sets=failed=initialSets=0;
  polls=hidden=suppressed=unknown=errors=0;
  started=until=heartbeat=lastTick=maxGap=0;
  for(int i=0;i<roleCount;i++){installedAt[i]=0;known[i]=NULL;}
  writing=used=0;dropped=bytes=0;part=1;
  failedIO=observeUntil=forceFlush=0;
  origin=now();
  wchar_t dir[MAX_PATH]={};
  if(!(logDirectory(dir,false)&&openFile(dir))&&!(logDirectory(dir,true)&&openFile(dir)))return false;
  buffers=new(std::nothrow) Buffer[2];
  if(!buffers){CloseHandle(file);file=INVALID_HANDLE_VALUE;return false;}
  InitializeCriticalSection(&lock);
  wake=CreateEvent(NULL,FALSE,FALSE,NULL);quit=CreateEvent(NULL,TRUE,FALSE,NULL);
  if(wake&&quit)thread=CreateThread(NULL,0,worker,this,0,NULL);
  if(!thread){closeResources();return false;}
  hooks[0]=SetWinEventHook(EVENT_SYSTEM_CAPTURESTART,EVENT_SYSTEM_MOVESIZEEND,NULL,eventProc,0,0,WINEVENT_OUTOFCONTEXT);
  hooks[1]=SetWinEventHook(EVENT_OBJECT_SHOW,EVENT_OBJECT_HIDE,NULL,eventProc,0,0,WINEVENT_OUTOFCONTEXT);
  hooks[2]=SetWinEventHook(EVENT_OBJECT_NAMECHANGE,EVENT_OBJECT_NAMECHANGE,NULL,eventProc,0,0,WINEVENT_OUTOFCONTEXT);
  line("START Waterdrop 5.59_GPT A/B elapsed_ms QPC render=%dx%d A=ANI(2x600j) canvasA=%dx%d inset=%d canvasB=%dx%d requested=%s",N,N,aniSide,aniSide,aniInset,N,N,formatName());
  line("LEGEND flags=0:hidden,1:showing,2:suppressed,-1:error role=-3:error,-2:null,-1:other,0:arrow,1:text,2:nwse,3:nesw,4:we,5:ns,6:move,7:wait,8:starting,9:cross,10:pen,11:hand");
  line("SOURCES captureMoveHook=%d cursorShowHideHook=%d cursorChangeHook=%d probeTarget_ms=2",
       int(hooks[0]!=NULL),int(hooks[1]!=NULL),int(hooks[2]!=NULL));
  flushSoon();return true;
 }
 void closeResources(){
  if(wake)CloseHandle(wake);
  if(quit)CloseHandle(quit);
  wake=quit=NULL;
  if(file!=INVALID_HANDLE_VALUE)CloseHandle(file);
  file=INVALID_HANDLE_VALUE;
  delete[] buffers;buffers=NULL;
  DeleteCriticalSection(&lock);
 }
 void stop(){
  if(!thread)return;
  active=false;
  for(auto &hook:hooks)if(hook){UnhookWinEvent(hook);hook=NULL;}
  line("STOP gestures=%u marks=%u setCalls=%u failures=%u",gestures,markers,sets,failed);
  SetEvent(quit);WaitForSingleObject(thread,INFINITE);CloseHandle(thread);thread=NULL;
  closeResources();
 }
 void resume(){
  if(!good())return;
  for(int i=0;i<roleCount;i++)(void)InterlockedExchangePointer(&known[i],slots[i].handle);
  lastTick=0;lastFlags=lastRole=lastVisual=lastSource=-9;lastHandle=NULL;
  lastGlass=lastColor=-1;lastWhite=0;lastReference=0;
  stats=GlassStats();
  active=true;line("RESUME");config();
 }
 void pause(){
  if(!active)return;
  if(down)endGesture("pause");
  active=move=false;until=0;
  InterlockedExchange(&observeUntil,0);
  line("PAUSE sets=%u",sets);flushSoon();
 }
 void mark(const char *source){
  if(!good())return;
  watch(true);
  line("MARK id=%u via=%s gesture=%u held=%d moving=%d flags=%d role=%d rev=%lu setCalls=%u failures=%u slotAge_ms=%.3f format=%s gestureFormat=%s",
       ++markers,source,gestures,int(down),int(move),lastFlags,lastRole,revision,sets,failed,slotAge(lastRole),formatName(),gestureFormat);
  config();flushSoon();
 }
 void raw(bool pressed){
  if(!active)return;
  watch(true);line("PRIMARY_%s",pressed?"DOWN":"UP");
 }
 void endGesture(const char *why){
  line("END gesture=%u reason=%s duration_ms=%.2f polls=%u hidden=%u suppressed=%u unknownOrNull=%u errors=%u setCalls=%u maxGap_ms=%.3f format=%s gestureFormat=%s",
   gestures,why,(now()-started)*1000.,polls,hidden,suppressed,unknown,errors,sets-initialSets,maxGap,formatName(),gestureFormat);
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
   gestureFormat=formatName();
   line("BEGIN gesture=%u rev=%lu preGap_ms=%.3f format=%s",++gestures,revision,gap,gestureFormat);config();
   // A static arrow may never publish another frame during the entire drag.
   if(owns)frame(lastMask,true);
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
   line("POLL flags=%d role=%d handleChanged=%d held=%d moving=%d rev=%lu slotRev=%lu gap_ms=%.3f sets=%u slotAge_ms=%.3f",
     f,r,int(ci.hCursor!=lastHandle),int(held),int(moving),revision,r>=0?slots[r].revision:0UL,gap,sets,slotAge(r));
   heartbeat=t+.15;
  }
  lastRole=r;lastFlags=f;lastHandle=ci.hCursor;
  if(!held&&down){watch();endGesture("release");}
 }
 // The ordinary SET trace is gesture-scoped. Record glass transitions
 // even without a held button, using scalar totals only.
 void glassSample(const GlassImage &image,const Mask &rendered){
  if(!active)return;
  int missed=0,solid=0,alphaSum=0,peak=0;
  for(int i=0;i<lens.count;i++){
   const LiquidLens::Ray &r=lens.rays[i];
   int x=image.ox+r.k%N,y=image.oy+r.k/N;
   if(!image.pixels||x<0||y<0||x>=image.w||y>=image.h)++missed;
   int alpha=rendered.b[r.k]>>24;
   peak=max(peak,alpha);
   if(r.coverage>=.95f){++solid;alphaSum+=alpha;}
  }
  int age=motion.started?desktop.ageMs:-1;
  bool outside=motion.started&&desktop.outOfBounds;
  bool empty=peak==0;
  if(empty)for(DWORD pixel:rendered.b)if(pixel>>24){empty=false;break;}
  int state=!motion.started?0:empty?9:!peak?1:desktop.retained()?(outside?10:11):image.pixels?(missed?2:3):
            age<0?4:outside?(age>150?5:6):age>150?7:8;
  if(state==lastGlass)return;
  const char *reasons[]={"idle","empty_body","partial","live","no_sample",
                         "outside_expired","outside","expired","unavailable","empty_frame","outside_held","expired_held"};
  double t=now();
  line("GLASS_SAMPLE state=%s age_ms=%d read_ms=%d missed=%d/%d body_alpha=%d peak_alpha=%d flags=%d role=%d previous_ms=%.2f setCalls=%u",
       reasons[state],age,age>=0?desktop.readMs():-1,missed,lens.count,
       solid?alphaSum/solid:-1,peak,lastFlags,lastRole,lastGlass<0?0.:(t-glassSince)*1000.,sets);
  lastGlass=state;glassSince=t;
 }
 void frame(const Mask &frame,bool baseline=false){
  if(!detailed())return;
  unsigned pixels=0,opaque=0;
  for(int k=0;k<N*N;k++){
   if(frame.b[k]||!(frame.a[k/8]&(128>>(k&7))))++pixels;
   if(frame.b[k]>>24)++opaque;
  }
  line("%s rev=%lu pixels=%u alphaPixels=%u hotspot=%d,%d stretch=%.3f press=%.3f drive=%.3f holdDir=%d braking=%d",
       baseline?"BASE_FRAME":"FRAME",revision,pixels,opaque,frame.hx,frame.hy,motion.pose.amount,motion.squash,motion.amount,
       int(motion.stopping),int(motion.reversing));
 }
 // Include ordinary motion outside the short gesture trace. Measure all
 // ticks here: TIMING lines alone are biased towards the slowest frames.
 void glassTiming(double start,double end){
  if(!active||!good()||material!=Liquid||!enabled){stats=GlassStats();return;}
  if(!stats.since)stats.since=start;
  ++stats.ticks;
  if(end-start>1./max(30.,refreshHz))++stats.slow;
  stats.longestTick=max(stats.longestTick,end-start);
  if(end-stats.since<1.)return;
  line("GLASS_STATS span_ms=%.0f ticks=%u over_period=%u tick_max_us=%.0f visible_sets=%u other_sets=%u set_max_us=%.0f",
       1000.*(end-stats.since),stats.ticks,stats.slow,1.e6*stats.longestTick,stats.visible,stats.other,1.e6*stats.longestSet);
  stats=GlassStats();stats.since=end;
 }
 void publish(int i,double begin,BOOL ok,DWORD error,bool restoring=false){
  if(material==Liquid&&!restoring){
   if(lastRole==i)++stats.visible;else ++stats.other;
   stats.longestSet=max(stats.longestSet,now()-begin);
  }
  ++sets;if(!ok)++failed;
  if(ok)installedAt[i]=restoring?0.:now();
  if(!ok||detailed())line("SET role=%d rev=%lu visibleRole=%d restore=%d ok=%d error=%lu cost_us=%.0f total=%u format=%s",
     i,revision,lastRole,int(restoring),int(ok),error,(now()-begin)*1.e6,sets,restoring?"original":formatName());
 }
} trace;

void CALLBACK CursorTrace::eventProc(HWINEVENTHOOK,DWORD event,HWND,LONG object,LONG,DWORD,DWORD stamp){
 if(!trace.active)return;
 if(event>=EVENT_OBJECT_CREATE&&object!=OBJID_CURSOR)return;
 const char *name=NULL;
 switch(event){
  case EVENT_SYSTEM_CAPTURESTART:name="CAPTURE_START";break;
  case EVENT_SYSTEM_CAPTUREEND:name="CAPTURE_END";break;
  case EVENT_SYSTEM_MOVESIZESTART:name="MOVE_START";trace.watch(true);break;
  case EVENT_SYSTEM_MOVESIZEEND:name="MOVE_END";trace.watch(true);break;
  case EVENT_OBJECT_HIDE:name="CURSOR_HIDE";break;
  case EVENT_OBJECT_SHOW:name="CURSOR_SHOW";break;
  case EVENT_OBJECT_NAMECHANGE:if(!trace.detailed())return;name="CURSOR_CHANGE";break;
  default:return;
 }
 trace.line("EVENT %s dispatchLag_ms=%lu gesture=%u",name,GetTickCount()-stamp,trace.gestures);
}
