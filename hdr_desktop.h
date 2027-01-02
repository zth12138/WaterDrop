#pragma once
#include <d3d11.h>
#include <cstddef>
#include <memory>
#include <new>
#include <vector>

// Only the Liquid desktop worker uses DXGI. The UI, animated cursor and
// preview stay in their existing straight-alpha, 8-bit sRGB representation.
namespace hdr {
// The portable MinGW 4.9 headers stop before the desktop duplication and
// advanced color interfaces. Local names keep these COM declarations usable
// with both that SDK and newer Windows SDKs. No new DLL imports at startup.
struct FrameInfo {
 LARGE_INTEGER present,mouse;
 UINT accumulated;
 BOOL coalesced,protectedContent;
 POINT pointer;
 BOOL visible;
 UINT metadataBytes,shapeBytes;
};
struct Duplication:IDXGIObject {
 virtual void STDMETHODCALLTYPE GetDesc(void*)=0;
 virtual HRESULT STDMETHODCALLTYPE AcquireNextFrame(UINT,FrameInfo*,IDXGIResource**)=0;
 virtual HRESULT STDMETHODCALLTYPE GetFrameDirtyRects(UINT,RECT*,UINT*)=0;
 virtual HRESULT STDMETHODCALLTYPE GetFrameMoveRects(UINT,void*,UINT*)=0;
 virtual HRESULT STDMETHODCALLTYPE GetFramePointerShape(UINT,void*,UINT*,void*)=0;
 virtual HRESULT STDMETHODCALLTYPE MapDesktopSurface(void*)=0;
 virtual HRESULT STDMETHODCALLTYPE UnMapDesktopSurface()=0;
 virtual HRESULT STDMETHODCALLTYPE ReleaseFrame()=0;
};
struct OutputDesc {
 WCHAR name[32]; RECT bounds; BOOL attached; DXGI_MODE_ROTATION rotation;
 HMONITOR monitor; UINT bits,colorSpace;
 FLOAT red[2],green[2],blue[2],white[2],minimum,maximum,fullFrame;
};
struct Output6:IDXGIOutput {
 virtual HRESULT STDMETHODCALLTYPE GetDisplayModeList1(DXGI_FORMAT,UINT,UINT*,void*)=0;
 virtual HRESULT STDMETHODCALLTYPE FindClosestMatchingMode1(const void*,void*,IUnknown*)=0;
 virtual HRESULT STDMETHODCALLTYPE GetDisplaySurfaceData1(void*)=0;
 virtual HRESULT STDMETHODCALLTYPE DuplicateOutput(IUnknown*,Duplication**)=0;
 virtual BOOL STDMETHODCALLTYPE SupportsOverlays()=0;
 virtual HRESULT STDMETHODCALLTYPE CheckOverlaySupport(DXGI_FORMAT,IUnknown*,UINT*)=0;
 virtual HRESULT STDMETHODCALLTYPE CheckOverlayColorSpaceSupport(DXGI_FORMAT,UINT,IUnknown*,UINT*)=0;
 virtual HRESULT STDMETHODCALLTYPE DuplicateOutput1(IUnknown*,UINT,UINT,const DXGI_FORMAT*,Duplication**)=0;
 virtual HRESULT STDMETHODCALLTYPE GetDesc1(OutputDesc*)=0;
};
template<class T> struct Ref {
 T *p=nullptr;
 Ref()=default;
 Ref(const Ref&)=delete;
 Ref& operator=(const Ref&)=delete;
 ~Ref(){reset();}
 void reset(){if(p){p->Release();p=nullptr;}}
 T *operator->()const{return p;}
};
struct Library {
 HMODULE mod=nullptr;
 FARPROC symbol(const wchar_t *name,const char *fn){
  if(!mod){
   wchar_t file[MAX_PATH];
   UINT n=GetSystemDirectoryW(file,MAX_PATH);
   if(!n||n+1+lstrlenW(name)>=MAX_PATH)return nullptr;
   file[n]=L'\\';lstrcpyW(file+n+1,name);
   mod=LoadLibraryW(file);
  }
  return mod?GetProcAddress(mod,fn):nullptr;
 }
 ~Library(){if(mod)FreeLibrary(mod);}
};

struct Probe {
 int mode=-1,enabled=-1,space=-1;
 LONG path=ERROR_NOT_FOUND,whiteStatus=ERROR_NOT_FOUND;
 UINT white=0;
 HRESULT error=S_OK;
 bool operator!=(const Probe &b)const{
  return mode!=b.mode||enabled!=b.enabled||space!=b.space||path!=b.path||
         whiteStatus!=b.whiteStatus||white!=b.white||error!=b.error;
 }
};

// DisplayConfig is a Win32 wire format. This MinGW 4.9 SDK lists both
// -1 and 0xffffffff in DISPLAYCONFIG_VIDEO_OUTPUT_TECHNOLOGY, so GCC
// makes that enum 8 bytes and the SDK's path 88 bytes. Windows writes 72.
// Keep the 32-bit fields explicit even when building for a 64-bit host.
struct DisplayTarget {
 LUID adapterId;
 UINT32 id,modeInfoIdx,outputTechnology,rotation,scaling;
 DISPLAYCONFIG_RATIONAL refreshRate;
 UINT32 scanLineOrdering;
 BOOL targetAvailable;
 UINT32 statusFlags;
};
struct DisplayPath {
 DISPLAYCONFIG_PATH_SOURCE_INFO sourceInfo;
 DisplayTarget targetInfo;
 UINT32 flags;
};
static_assert(sizeof(DisplayPath)==72&&sizeof(DisplayTarget)==48&&
              offsetof(DisplayPath,targetInfo)==20&&offsetof(DisplayTarget,id)==8&&
              offsetof(DisplayPath,flags)==68,"Unexpected QueryDisplayConfig path layout");
static_assert(sizeof(DISPLAYCONFIG_MODE_INFO)==64&&sizeof(DISPLAYCONFIG_SOURCE_DEVICE_NAME)==84&&
              sizeof(DISPLAYCONFIG_DEVICE_INFO_HEADER)==20,"Unexpected DisplayConfig packet layout");
using ReadPaths=LONG (WINAPI *)(UINT32,UINT32*,DisplayPath*,UINT32*,DISPLAYCONFIG_MODE_INFO*,DISPLAYCONFIG_TOPOLOGY_ID*);
struct Monitor {
 HMODULE user=GetModuleHandleW(L"user32.dll");
 decltype(&GetDisplayConfigBufferSizes) sizes=(decltype(&GetDisplayConfigBufferSizes))GetProcAddress(user,"GetDisplayConfigBufferSizes");
 ReadPaths query=(ReadPaths)GetProcAddress(user,"QueryDisplayConfig");
 decltype(&DisplayConfigGetDeviceInfo) deviceInfo=(decltype(&DisplayConfigGetDeviceInfo))GetProcAddress(user,"DisplayConfigGetDeviceInfo");
 HMONITOR handle=nullptr;
 MONITORINFOEXW info={};
 LUID adapter={};
 UINT id=0;
 Probe probe;
 bool valid=false;
 bool hdrSignal()const{
  // DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020. A WCG-only desktop
  // must not be classified as HDR just because advanced color is enabled.
  return probe.space==12||probe.mode==2;
 }
 void select(HMONITOR current){
  handle=current;valid=false;probe=Probe();
  info.cbSize=sizeof(info);
  if(!current||!GetMonitorInfoW(current,(MONITORINFO*)&info))return;
  if(!sizes||!query||!deviceInfo){probe.path=ERROR_PROC_NOT_FOUND;return;}
  for(int attempt=0;attempt<3;attempt++){
   UINT paths=0,modes=0;
   probe.path=sizes(QDC_ONLY_ACTIVE_PATHS,&paths,&modes);
   if(probe.path!=ERROR_SUCCESS||!paths||!modes)return;
   std::vector<DisplayPath> list(paths);
   std::vector<DISPLAYCONFIG_MODE_INFO> config(modes);
   probe.path=query(QDC_ONLY_ACTIVE_PATHS,&paths,list.data(),&modes,config.data(),NULL);
   if(probe.path==ERROR_INSUFFICIENT_BUFFER)continue;
   if(probe.path!=ERROR_SUCCESS)return;
   probe.path=ERROR_NOT_FOUND;
   for(UINT i=0;i<paths;i++){
    const auto &path=list[i];
    DISPLAYCONFIG_SOURCE_DEVICE_NAME source={};
    source.header={DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME,sizeof(source),path.sourceInfo.adapterId,path.sourceInfo.id};
    LONG result=deviceInfo(&source.header);
    bool match=result==ERROR_SUCCESS&&!lstrcmpiW(info.szDevice,source.viewGdiDeviceName);
    if(!match&&path.sourceInfo.modeInfoIdx<modes){
     // Some hybrid drivers expose a different source name to GDI.
     const auto &m=config[path.sourceInfo.modeInfoIdx];
     const auto &s=m.sourceMode;
     const RECT &r=info.rcMonitor;
     match=m.infoType==DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE&&s.position.x==r.left&&s.position.y==r.top&&
           s.width==UINT(r.right-r.left)&&s.height==UINT(r.bottom-r.top);
    }
    if(!match)continue;
    adapter=path.targetInfo.adapterId;id=path.targetInfo.id;
    valid=true;probe.path=ERROR_SUCCESS;return;
   }
   return;
  }
 }
 void refresh(){
  if(!valid)return;
  struct ActiveColor {DISPLAYCONFIG_DEVICE_INFO_HEADER h;UINT flags,encoding,bits,mode;};
  struct LegacyColor {DISPLAYCONFIG_DEVICE_INFO_HEADER h;UINT flags,encoding,bits;};
  struct WhiteLevel {DISPLAYCONFIG_DEVICE_INFO_HEADER h;ULONG level;};
  static_assert(sizeof(ActiveColor)==36&&sizeof(LegacyColor)==32&&sizeof(WhiteLevel)==24,
                "Unexpected DisplayConfig color packet layout");
  ActiveColor color={};
  color.h={DISPLAYCONFIG_DEVICE_INFO_TYPE(15),sizeof(color),adapter,id};
  probe.mode=deviceInfo(&color.h)==ERROR_SUCCESS?int(color.mode):-1;
  LegacyColor legacy={};
  legacy.h={DISPLAYCONFIG_DEVICE_INFO_TYPE(9),sizeof(legacy),adapter,id};
  probe.enabled=deviceInfo(&legacy.h)==ERROR_SUCCESS?int((legacy.flags>>1)&1):-1;
  // The target's SDR white level is an independent query. The older
  // advanced-color bit and the newer mode can disagree on some drivers.
  WhiteLevel w={};
  w.h={DISPLAYCONFIG_DEVICE_INFO_TYPE(11),sizeof(w),adapter,id};
  probe.whiteStatus=deviceInfo(&w.h);
  if(probe.whiteStatus==ERROR_SUCCESS&&w.level>=1000&&w.level<=12500)probe.white=w.level;
 }
};

// FP16 desktop surfaces contain linear scRGB in units of 80 nits. The SDR
// white point is per output, in thousandths of that same reference white.
#if defined(__GNUC__) && defined(__i386__)
#pragma GCC push_options
#pragma GCC target("sse2,fpmath=sse")
#endif
struct SrgbEncoder {
 BYTE srgb[4097];
 SrgbEncoder(){
  for(int i=0;i<=4096;i++){
   float x=i/4096.f;
   float y=x<=.0031308f?12.92f*x:1.055f*powf(x,1.f/2.4f)-.055f;
   srgb[i]=BYTE(y*255.f+.5f);
  }
 }
 BYTE encode(float v)const{return srgb[int(min(1.f,max(0.f,v))*4096.f+.5f)];}
};

// Windows still accepts an 8-bit ANI on an HDR10 output. Some native
// cursor planes appear to expand the primaries relative to desktop SDR.
// Interpolate in linear light between identity and the D65 Rec.709 to
// Rec.2020 primary matrix. Keep the sRGB transfer and straight alpha.
// This is an adjustable output compensation, not a conversion to PQ.
struct CursorGamut : SrgbEncoder {
 float decode[256];
 CursorGamut(){
  for(int i=0;i<256;i++){
   float s=i/255.f;
   decode[i]=s<=.04045f?s/12.92f:powf((s+.055f)/1.055f,2.4f);
  }
 }
 DWORD adjust(DWORD pixel,float mix)const{
  const float r=decode[(pixel>>16)&255],g=decode[(pixel>>8)&255],b=decode[pixel&255];
  float x=r+mix*(.3292830f*(g-r)+.0433136f*(b-r));
  float y=g+mix*(.0690973f*(r-g)+.0113623f*(b-g));
  float z=b+mix*(.0163914f*(r-b)+.0880133f*(g-b));
  return (pixel&0xff000000u)|(DWORD(encode(x))<<16)|(DWORD(encode(y))<<8)|encode(z);
 }
};

struct Color : SrgbEncoder {
 float linear[65536];
 void setup(UINT white){
  const float inv=1000.f/white;
  for(unsigned n=0;n<32768;n++){
   int exponent=n>>10,mantissa=n&1023;
   float v=exponent==31?0.f:exponent?ldexpf(1.f+mantissa/1024.f,exponent-15):ldexpf(float(mantissa),-24);
   linear[n]=v*inv;linear[n+32768]=-linear[n];
  }
 }
 DWORD pack(float r,float g,float b)const{
  // Compress out-of-gamut primaries towards a neutral of equal luminance,
  // then use one soft shoulder for all channels to preserve highlight hue.
  float low=min(r,min(g,b));
  if(low<0.f){
   float y=.2126f*r+.7152f*g+.0722f*b;
   if(y<=0.f)return 0;
   float f=y/(y-low);
   r=(r-low)*f;g=(g-low)*f;b=(b-low)*f;
  }
  float peak=max(r,max(g,b));
  if(peak>.96f){
   float factor=(1.f-.0016f/(peak-.92f))/peak;
   r*=factor;g*=factor;b*=factor;
  }
  return (DWORD(encode(r))<<16)|(DWORD(encode(g))<<8)|encode(b);
 }
};

// Only copy the requested rectangle off the duplication surface. Map the
// original FP16 pixels in display order, including portrait monitors.
struct Region {
 Ref<ID3D11Texture2D> stage,pyramid;
 Ref<ID3D11ShaderResourceView> view;
 std::unique_ptr<DWORD[]> cache;
 int x=0,y=0,w=0,h=0,dw=0,dh=0;
 bool cached=false;
 void clear(){
  if(cache)SecureZeroMemory(cache.get(),dw*dh*sizeof(DWORD));
  cache.reset();view.reset();pyramid.reset();stage.reset();cached=false;
 }
 ~Region(){clear();}
 bool read(ID3D11Device *device,ID3D11DeviceContext *ctx,ID3D11Texture2D *frame,
           const Color &color,const OutputDesc &out,int left,int top,int width,int height,
           DWORD *dst,int cols,int rows){
  if(!frame){
   if(!cached||x!=left||y!=top||w!=width||h!=height||dw!=cols||dh!=rows)return false;
   memcpy(dst,cache.get(),cols*rows*sizeof(DWORD));return true;
  }
  int sx=left-out.bounds.left,sy=top-out.bounds.top;
  int sw=out.bounds.right-out.bounds.left,sh=out.bounds.bottom-out.bounds.top;
  if(sx<0||sy<0||sx+width>sw||sy+height>sh||!cols||!rows)return false;
  int u=sx,v=sy,tw=width,th=height;
  switch(out.rotation){
   case DXGI_MODE_ROTATION_ROTATE90:u=sy;v=sw-sx-width;swap(tw,th);break;
   case DXGI_MODE_ROTATION_ROTATE180:u=sw-sx-width;v=sh-sy-height;break;
   case DXGI_MODE_ROTATION_ROTATE270:u=sh-sy-height;v=sx;swap(tw,th);break;
   default:break;
  }
  D3D11_TEXTURE2D_DESC desc={};
  frame->GetDesc(&desc);
  if(desc.Format!=DXGI_FORMAT_R16G16B16A16_FLOAT||u<0||v<0||
     UINT(u+tw)>desc.Width||UINT(v+th)>desc.Height||desc.SampleDesc.Count!=1)return false;
  if(!stage.p||w!=width||h!=height||dw!=cols||dh!=rows){
   clear();
   D3D11_TEXTURE2D_DESC spec={};
   spec.Width=tw;spec.Height=th;spec.MipLevels=1;spec.ArraySize=1;
   spec.Format=desc.Format;spec.SampleDesc.Count=1;spec.Usage=D3D11_USAGE_STAGING;
   spec.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
   // For the usual 1280 x 960 light field, filter in linear FP16 on the
   // GPU. Read back only mip 3 (160 x 120) instead of the full rectangle.
   UINT support=0;
   if(width==8*cols&&height==8*rows&&SUCCEEDED(device->CheckFormatSupport(desc.Format,&support))&&
      (support&D3D11_FORMAT_SUPPORT_MIP_AUTOGEN)){
    D3D11_TEXTURE2D_DESC gpu=spec;
    gpu.MipLevels=4;gpu.CPUAccessFlags=0;gpu.Usage=D3D11_USAGE_DEFAULT;
    gpu.BindFlags=D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE;
    gpu.MiscFlags=D3D11_RESOURCE_MISC_GENERATE_MIPS;
    if(SUCCEEDED(device->CreateTexture2D(&gpu,nullptr,&pyramid.p))&&
       SUCCEEDED(device->CreateShaderResourceView(pyramid.p,nullptr,&view.p))){
     spec.Width/=8;spec.Height/=8;
    }else pyramid.reset();
   }
   if(FAILED(device->CreateTexture2D(&spec,nullptr,&stage.p))){clear();return false;}
   cache.reset(new(std::nothrow) DWORD[cols*rows]);
   if(!cache){clear();return false;}
  }
  x=left;y=top;w=width;h=height;dw=cols;dh=rows;cached=false;
  D3D11_BOX box={UINT(u),UINT(v),0,UINT(u+tw),UINT(v+th),1};
  if(view.p){
   ctx->CopySubresourceRegion(pyramid.p,0,0,0,0,frame,0,&box);
   ctx->GenerateMips(view.p);
   ctx->CopySubresourceRegion(stage.p,0,0,0,0,pyramid.p,3,nullptr);
   tw/=8;th/=8;
  }else ctx->CopySubresourceRegion(stage.p,0,0,0,0,frame,0,&box);
  D3D11_MAPPED_SUBRESOURCE map={};
  if(FAILED(ctx->Map(stage.p,0,D3D11_MAP_READ,0,&map)))return false;
  const WORD *base=static_cast<const WORD*>(map.pData);
  int pitch=map.RowPitch/2,ax=4,ay=pitch;
  switch(out.rotation){
   case DXGI_MODE_ROTATION_ROTATE90:base+=(th-1)*pitch;ax=-pitch;ay=4;break;
   case DXGI_MODE_ROTATION_ROTATE180:base+=(th-1)*pitch+(tw-1)*4;ax=-4;ay=-pitch;break;
   case DXGI_MODE_ROTATION_ROTATE270:base+=(tw-1)*4;ax=pitch;ay=-4;break;
   default:break;
  }
  if(view.p||(cols==w&&rows==h)){
   for(int j=0;j<rows;j++)for(int i=0;i<cols;i++){
    const WORD *p=base+j*ay+i*ax;
    dst[j*cols+i]=color.pack(color.linear[p[0]],color.linear[p[1]],color.linear[p[2]]);
   }
  }else{
   // Integrate a stratified grid in linear light before encoding the
   // 160 x 120 environment, using the same white point as the sharp patch.
   for(int j=0;j<rows;j++)for(int i=0;i<cols;i++){
    float r=0,g=0,b=0;
    for(int iy=1;iy<8;iy+=2){
     const WORD *line=base+((j*8+iy)*h/(rows*8))*ay;
     for(int ix=1;ix<8;ix+=2){
      const WORD *p=line+((i*8+ix)*w/(cols*8))*ax;
      r+=color.linear[p[0]];g+=color.linear[p[1]];b+=color.linear[p[2]];
     }
    }
    dst[j*cols+i]=color.pack(r/16.f,g/16.f,b/16.f);
   }
  }
  ctx->Unmap(stage.p,0);
  memcpy(cache.get(),dst,cols*rows*sizeof(DWORD));cached=true;
  return true;
 }
};

#if defined(__GNUC__) && defined(__i386__)
#pragma GCC pop_options
#endif
enum Route { Standard,LinearHDR,Unavailable,Embedded,NotFloat,NoWhite,Waiting };
class Desktop {
 Library dxgi,d3d;
 Monitor screen;
 OutputDesc output={};
 Ref<ID3D11Device> device;
 Ref<ID3D11DeviceContext> context;
 Ref<Duplication> dupe;
 Ref<ID3D11Texture2D> frame;
 std::unique_ptr<Color> color;
 Region detail,light;
 bool acquired=false,separate=false;
 ULONGLONG checkAt=0,retryAt=0;
 UINT effectiveWhite=0;
 void close(){
  finish();
  detail.clear();light.clear();
  dupe.reset();context.reset();device.reset();color.reset();
  separate=false;
 }
 bool fail(HRESULT hr){screen.probe.error=hr;return false;}
 bool connect(){
  screen.probe.space=-1;screen.probe.error=S_OK;
  route=Unavailable;
  typedef HRESULT (WINAPI *MakeFactory)(REFIID,void**);
  auto factoryFn=(MakeFactory)dxgi.symbol(L"dxgi.dll","CreateDXGIFactory1");
  if(!factoryFn)return fail(E_NOINTERFACE);
  const GUID factoryID={0x770aae78,0xf26f,0x4dba,{0xa8,0x29,0x25,0x3c,0x83,0xd1,0xb3,0x87}};
  const GUID outputID={0x068346e8,0xaaec,0x4b84,{0xad,0xd7,0x13,0x7f,0x51,0x3f,0x77,0xa1}};
  Ref<IDXGIFactory1> factory;
  HRESULT hr=factoryFn(factoryID,(void**)&factory.p);
  if(FAILED(hr))return fail(hr);
  for(UINT i=0;;i++){
   Ref<IDXGIAdapter1> adapter;
   if(FAILED(factory->EnumAdapters1(i,&adapter.p)))break;
   for(UINT j=0;;j++){
    Ref<IDXGIOutput> target;
    if(FAILED(adapter->EnumOutputs(j,&target.p)))break;
    DXGI_OUTPUT_DESC desc={};
    if(FAILED(target->GetDesc(&desc))||!desc.AttachedToDesktop||
       (desc.Monitor!=screen.handle&&lstrcmpiW(desc.DeviceName,screen.info.szDevice)))continue;
    Ref<Output6> out;
    hr=target->QueryInterface(outputID,(void**)&out.p);
    if(FAILED(hr))return fail(hr);
    hr=out->GetDesc1(&output);
    if(FAILED(hr))return fail(hr);
    screen.probe.space=int(output.colorSpace);
    if(!screen.hdrSignal()){route=Standard;return false;}
    // Only a positively identified HDR output may use the nominal 203 nit
    // reference if Windows cannot report a white level. Log this explicitly.
    effectiveWhite=screen.probe.white?screen.probe.white:2538;
    auto deviceFn=(decltype(&D3D11CreateDevice))d3d.symbol(L"d3d11.dll","D3D11CreateDevice");
    if(!deviceFn)return fail(E_NOINTERFACE);
    hr=deviceFn(adapter.p,D3D_DRIVER_TYPE_UNKNOWN,NULL,D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                NULL,0,D3D11_SDK_VERSION,&device.p,NULL,&context.p);
    if(FAILED(hr))return fail(hr);
    const DXGI_FORMAT formats[]={DXGI_FORMAT_R16G16B16A16_FLOAT,DXGI_FORMAT_B8G8R8A8_UNORM};
    hr=out->DuplicateOutput1(device.p,0,2,formats,&dupe.p);
    if(FAILED(hr))return fail(hr);
    color.reset(new(std::nothrow) Color);
    if(!color)return fail(E_OUTOFMEMORY);
    color->setup(effectiveWhite);return true;
   }
  }
  return fail(DXGI_ERROR_NOT_FOUND);
 }
public:
 Route route=Standard;
 UINT white()const{return screen.hdrSignal()?effectiveWhite:0;}
 const Probe &probe()const{return screen.probe;}
 const RECT &bounds()const{return output.bounds;}
 void cachedBounds(bool wide,POINT p,int &x,int &y,int &w,int &h)const{
  // A pointer report can lead the next DXGI notification. Keep the
  // unchanged sample in its real screen coordinates, never at a new origin.
  const Region &area=wide?light:detail;
  if(!frame.p&&area.cached&&p.x>=area.x&&p.x<area.x+area.w&&p.y>=area.y&&p.y<area.y+area.h){
   x=area.x;y=area.y;w=area.w;h=area.h;
  }
 }
 void finish(){
  frame.reset();
  if(acquired){dupe->ReleaseFrame();acquired=false;}
 }
 ~Desktop(){close();}
 bool begin(POINT point){
  finish();
  ULONGLONG now=GetTickCount64();
  HMONITOR monitor=MonitorFromPoint(point,MONITOR_DEFAULTTONEAREST);
  if(monitor!=screen.handle){
   close();screen.select(monitor);checkAt=retryAt=0;effectiveWhite=0;
  }
  if(now>=checkAt){
   Probe old=screen.probe;
   if(!screen.valid){
    screen.select(monitor);
    screen.probe.space=old.space;screen.probe.error=old.error;
   }
   screen.refresh();checkAt=now+1500;
   if(old.mode!=screen.probe.mode||old.enabled!=screen.probe.enabled){
    close();retryAt=0;
   }else if(dupe.p&&screen.probe.white&&screen.probe.white!=effectiveWhite){
    effectiveWhite=screen.probe.white;color->setup(effectiveWhite);
    detail.cached=light.cached=false;
   }
  }
  if(now<retryAt)return false;
  // Probe DXGI even when DisplayConfig cannot resolve the target or
  // reports SDR. Never create a duplication session on an SDR output.
  if(!dupe.p&&!connect()){
   close();retryAt=now+(route==Standard?10000:5000);return false;
  }
  Ref<IDXGIResource> resource;
  FrameInfo info={};
  HRESULT hr=dupe->AcquireNextFrame(0,&info,&resource.p);
  if(hr==DXGI_ERROR_WAIT_TIMEOUT){
   // An unchanged desktop need not generate any new frames.
   if(!separate||!detail.cached){route=Waiting;return false;}
   route=LinearHDR;return true;
  }
  if(FAILED(hr)){close();retryAt=now+1500;route=Unavailable;return fail(hr);}
  acquired=true;screen.probe.error=S_OK;
  if(info.mouse.QuadPart||info.visible)separate=info.visible!=FALSE;
  if(!separate){
   // The pointer may already be baked into this surface. Never feed
   // its image into the next refraction or the environment lighting.
   detail.cached=light.cached=false;
   route=Embedded;finish();return false;
  }
  const GUID textureID={0x6f15aaf2,0xd208,0x4e89,{0x9a,0xb4,0x48,0x95,0x35,0xd3,0x4f,0x9c}};
  hr=resource.p?resource->QueryInterface(textureID,(void**)&frame.p):E_POINTER;
  if(FAILED(hr)){
   close();route=Unavailable;retryAt=now+1500;return fail(hr);
  }
  D3D11_TEXTURE2D_DESC desc={};frame->GetDesc(&desc);
  if(desc.Format!=DXGI_FORMAT_R16G16B16A16_FLOAT){
   close();route=NotFloat;retryAt=now+5000;return false;
  }
  route=LinearHDR;return true;
 }
 bool read(bool wide,int x,int y,int w,int h,DWORD *dst,int cols,int rows){
  Region &area=wide?light:detail;
  return area.read(device.p,context.p,frame.p,*color,output,x,y,w,h,dst,cols,rows);
 }
};
} // namespace hdr
