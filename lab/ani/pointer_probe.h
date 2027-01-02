#pragma once
#include <d3d11.h>

// Optional DXGI 1.2 observer. This MinGW SDK exposes the DXGI 1.1 base
// interfaces but omits desktop duplication. Declare the documented ABI
// extensions locally. Load the two OS entry points only on explicit opt-in.
namespace pointer_probe {
struct Position { POINT xy; BOOL visible; };
struct Frame {
 LARGE_INTEGER present,mouse;
 UINT accumulated;
 BOOL coalesced,masked;
 Position pointer;
 UINT metadata,shapeBytes;
};
struct Shape { UINT type,width,height,pitch; POINT hotspot; };
struct Duplication:IDXGIObject {
 virtual void STDMETHODCALLTYPE GetDesc(void*)=0;
 virtual HRESULT STDMETHODCALLTYPE AcquireNextFrame(UINT,Frame*,IDXGIResource**)=0;
 virtual HRESULT STDMETHODCALLTYPE GetFrameDirtyRects(UINT,RECT*,UINT*)=0;
 virtual HRESULT STDMETHODCALLTYPE GetFrameMoveRects(UINT,void*,UINT*)=0;
 virtual HRESULT STDMETHODCALLTYPE GetFramePointerShape(UINT,void*,UINT*,Shape*)=0;
 virtual HRESULT STDMETHODCALLTYPE MapDesktopSurface(void*)=0;
 virtual HRESULT STDMETHODCALLTYPE UnMapDesktopSurface()=0;
 virtual HRESULT STDMETHODCALLTYPE ReleaseFrame()=0;
};
struct Output1:IDXGIOutput {
 virtual HRESULT STDMETHODCALLTYPE GetDisplayModeList1(DXGI_FORMAT,UINT,UINT*,void*)=0;
 virtual HRESULT STDMETHODCALLTYPE FindClosestMatchingMode1(const void*,void*,IUnknown*)=0;
 virtual HRESULT STDMETHODCALLTYPE GetDisplaySurfaceData1(IDXGIResource*)=0;
 virtual HRESULT STDMETHODCALLTYPE DuplicateOutput(IUnknown*,Duplication**)=0;
};
static const GUID factoryId={0x770aae78,0xf26f,0x4dba,{0xa8,0x29,0x25,0x3c,0x83,0xd1,0xb3,0x87}};
static const GUID output1Id={0x00cddea8,0x939b,0x4b83,{0xa3,0x40,0xa6,0x85,0x22,0x66,0x66,0xcc}};
template<class T> struct Ref {
 T *p=NULL;
 ~Ref(){reset();}
 void reset(){if(p)p->Release();p=NULL;}
 T* operator->(){return p;}
};
struct Probe {
 HANDLE worker=NULL,quit=NULL;
 volatile LONG state=0;
 Ref<ID3D11Device> device;
 Ref<Duplication> dup;
 typedef HRESULT (WINAPI *FactoryFn)(REFIID,void**);
 FactoryFn createFactory=NULL;
 PFN_D3D11_CREATE_DEVICE createDevice=NULL;
 int status(){return int(InterlockedCompareExchange(&state,0,0));}
 void set(int n){InterlockedExchange(&state,n);}
 static DWORD WINAPI thread(void* self){return ((Probe*)self)->run();}
 void start(){
  if(worker)return;
  set(1);quit=CreateEventW(NULL,TRUE,FALSE,NULL);
  if(quit)worker=CreateThread(NULL,0,thread,this,0,NULL);
  if(!worker){
   set(4);trace.line("DXGI_THREAD_FAIL error=%lu",GetLastError());
   if(quit)CloseHandle(quit);
   quit=NULL;
  }
 }
 void stop(){
  if(worker){
   SetEvent(quit);WaitForSingleObject(worker,INFINITE);
   CloseHandle(worker);CloseHandle(quit);worker=quit=NULL;
   trace.line("DXGI_OFF");
  }
  set(0);
 }
 HRESULT bind(HMONITOR monitor){
  Ref<IDXGIFactory1> factory;
  HRESULT hr=createFactory(factoryId,(void**)&factory.p);
  if(FAILED(hr))return hr;
  for(UINT i=0;;i++){
   Ref<IDXGIAdapter1> adapter;
   hr=factory->EnumAdapters1(i,&adapter.p);
   if(FAILED(hr))return hr;
   for(UINT j=0;;j++){
    Ref<IDXGIOutput> output;
    hr=adapter->EnumOutputs(j,&output.p);
    if(FAILED(hr))break;
    DXGI_OUTPUT_DESC desc={};
    if(FAILED(output->GetDesc(&desc))||!desc.AttachedToDesktop||desc.Monitor!=monitor)continue;
    Ref<Output1> output1;
    hr=output->QueryInterface(output1Id,(void**)&output1.p);
    if(FAILED(hr))return hr;
    hr=createDevice(adapter.p,D3D_DRIVER_TYPE_UNKNOWN,NULL,0,NULL,0,D3D11_SDK_VERSION,&device.p,NULL,NULL);
    if(FAILED(hr))return hr;
    return output1->DuplicateOutput(device.p,&dup.p);
   }
  }
 }
 void observe(){
  HMONITOR monitor=NULL;
  int lastVisible=-1,errors=0;
  double lastReportMs=-1.;
  bool firstReport=true;
  LONG group=-1;
  unsigned reports=0,shapes=0,frames=0;
  double reportAt=now()+1.;
  Shape previous={};
  std::vector<BYTE> last,scratch;
  while(WaitForSingleObject(quit,0)==WAIT_TIMEOUT){
   POINT p={};
   if(!GetCursorPos(&p)){WaitForSingleObject(quit,100);continue;}
   HMONITOR target=MonitorFromPoint(p,MONITOR_DEFAULTTONEAREST);
   if(!dup.p||target!=monitor){
    dup.reset();device.reset();set(1);monitor=target;
    HRESULT hr=bind(monitor);
    if(FAILED(hr)){
     trace.line("DXGI_UNAVAILABLE hr=0x%08lx",DWORD(hr));set(4);break;
    }
    set(2);lastVisible=-1;lastReportMs=-1.;firstReport=true;last.clear();
    trace.line("DXGI_READY pointerMetadataOnly=1");
   }
   Frame info={};
   IDXGIResource *surface=NULL;
   HRESULT hr=dup->AcquireNextFrame(50,&info,&surface);
   // Never query, map, copy or save the desktop surface.
   if(surface)surface->Release();
   if(hr==HRESULT(0x887A0027L))continue; // DXGI_ERROR_WAIT_TIMEOUT
   if(FAILED(hr)){
    trace.line("DXGI_ACQUIRE hr=0x%08lx",DWORD(hr));dup.reset();
    if(++errors>2){set(4);break;}
    WaitForSingleObject(quit,300);continue;
   }
   errors=0;
   UINT used=0;Shape shape={};
   HRESULT shapeResult=S_FALSE;
   if(info.shapeBytes&&info.shapeBytes<=4*1024*1024){
    scratch.resize(info.shapeBytes);
    shapeResult=dup->GetFramePointerShape(info.shapeBytes,scratch.data(),&used,&shape);
   }
   HRESULT released=dup->ReleaseFrame();
   if(FAILED(released)){trace.line("DXGI_RELEASE hr=0x%08lx",DWORD(released));dup.reset();}
   // A canvas switch can wake AcquireNextFrame with the only 1 -> 0
   // report. Never discard that frame. Carry the last observation across
   // groups on the same output, explicitly distinguishing it from new data.
   LONG current=InterlockedCompareExchange(&trace.group,0,0);
   if(current!=group){
    trace.line("DXGI_BASELINE previousGroup=%ld lastKnownSeparate=%d lastReport_ms=%.3f",group,lastVisible,lastReportMs);
    group=current;firstReport=true;last.clear();
    frames=reports=shapes=0;reportAt=now()+1.;
   }
   ++frames;
   double stamp=info.mouse.QuadPart?(double(info.mouse.QuadPart)/freq.QuadPart-trace.origin)*1.e3:-1.;
   if(info.mouse.QuadPart){
    ++reports;
    int visible=info.pointer.visible?1:0;
    lastReportMs=stamp;
    if(firstReport||lastVisible!=visible){
     trace.line("DXGI_POINTER update_ms=%.3f separateVisible=%d accumulated=%u",stamp,visible,info.accumulated);
     lastVisible=visible;firstReport=false;
    }
    if(status()==2)set(3);
   }
   if(info.shapeBytes){
    if(shapeResult==S_OK&&used&&used<=scratch.size()){
     ++shapes;
     int changed=last.empty()?-1:int(used!=last.size()||memcmp(&previous,&shape,sizeof(shape))||
                                     memcmp(last.data(),scratch.data(),used));
     trace.line("DXGI_SHAPE update_ms=%.3f type=%u width=%u height=%u pitch=%u hx=%ld hy=%ld bytes=%u changed=%d",
       stamp,shape.type,shape.width,shape.height,shape.pitch,shape.hotspot.x,shape.hotspot.y,used,changed);
     if(changed){last.assign(scratch.begin(),scratch.begin()+used);previous=shape;}
     set(3);
    }else trace.line("DXGI_SHAPE_SKIP hr=0x%08lx bytes=%u",DWORD(shapeResult),info.shapeBytes);
   }
   if(now()>=reportAt){
    trace.line("DXGI_STATS frames=%u pointerReports=%u shapes=%u separateVisible=%d lastReport_ms=%.3f",frames,reports,shapes,lastVisible,lastReportMs);
    frames=reports=shapes=0;reportAt=now()+1.;
   }
  }
 }
 DWORD run(){
  HMODULE dxgi=LoadLibraryW(L"dxgi.dll"),d3d=LoadLibraryW(L"d3d11.dll");
  createFactory=dxgi?(FactoryFn)GetProcAddress(dxgi,"CreateDXGIFactory1"):NULL;
  createDevice=d3d?(PFN_D3D11_CREATE_DEVICE)GetProcAddress(d3d,"D3D11CreateDevice"):NULL;
  if(createFactory&&createDevice)observe();
  else{trace.line("DXGI_MISSING");set(4);}
  dup.reset();device.reset();
  if(d3d)FreeLibrary(d3d);
  if(dxgi)FreeLibrary(dxgi);
  return 0;
 }
};
}
pointer_probe::Probe probe;
