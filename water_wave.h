#pragma once
#include <algorithm>
#include <cmath>

// The desktop and preview use the same capillary wave field and optics.
#if defined(__GNUC__) && defined(__i386__)
// x87 float-to-int conversions change the rounding mode in the inner loop.
// SSE2 is part of the Windows 10 baseline. Keep this local to the wave.
#pragma GCC push_options
#pragma GCC target("sse2,fpmath=sse")
#endif
namespace water {
inline double lifetime(){return .64;}
inline double sizeFor(int width){return .65+.35*width/54.;}
// Percentages relative to the original 5.54 pulse. Each press keeps a copy.
struct Parameters {
 int range,frequency,amplitude;
 Parameters(int r=100,int f=100,int a=100):range(r),frequency(f),amplitude(a){}
};
inline double unit(double v){return std::min(1.,std::max(0.,v));}
inline double ease(double v){v=unit(v);return v*v*(3.-2.*v);}
// Signed surface derivatives for a single travelling pulse. A sample holds
// g/r and (g' - g/r)/r^2 where g is the negative radial height derivative.
// Multiplying by the pixel radius vector reconstructs the normal and its
// full 2D derivative, including the tangential curvature of a circular wave.
struct Wave {
 enum { Limit=640 };
 struct Sample {float radial,anisotropy;};
 Sample table[Limit+2];
 int x,y,inner,outer;
 static double distance(double age){return 209.*age+42.*(1.-exp(-8.*age));}
 bool prepare(int cx,int cy,double age,double scale,const Parameters &p){
  if(age<=0.||age>=lifetime()||scale<=0.||p.frequency<=0)return false;
  x=cx;y=cy;
  const double travel=distance(age),front=travel*p.range*.01;
  const double width=(9.4+.018*travel)*p.range/p.frequency;
  const double spread=scale*width;
  if(spread<=0.)return false;
  const double strength=ease(age/.037)*exp(-1.46*age)*(1.-ease((age-.385)/.255));
  // At small incidence angles a 48 px optical depth displaces the image
  // by about 12 px per unit of slope. Retain the 5.55 displacement scale.
  const double gain=std::min(12.4,std::min(width,9.4+.018*travel)*1.095)*scale/12.;
  const double amplitude=strength*gain*p.amplitude*.01;
  inner=std::max(0,int(floor(scale*front-9.1*spread)));
  outer=std::min(int(Limit),int(ceil(scale*front+3.9*spread)));
  if(inner>=outer)return false;
  for(int r=inner;r<=outer+1;r++){
   const double phase=(r/scale-front)/width;
   double slope=0.,curvature=0.;
   // Leading crest and two damped echoes. Differentiate the same height
   // profile (1 - 2k - k*v^2) exp(-v^2/2) twice, keeping both signs.
   const double k=.105;
   for(int j=0;j<3;j++){
    double v=phase+j*2.64,v2=v*v;
    double a=(j==0?1.:j==1?.51:.19)*exp(-.5*v2);
    slope+=a*v*(1.-k*v2);
    curvature+=a*(1.-(1.+3.*k)*v2+k*v2*v2);
   }
   double u=unit(r/(10.*scale)),fade=ease(u);
   double inv=1./std::max(r,1);
   double g=amplitude*fade*slope*inv;
   double dg=amplitude*(fade*curvature/spread+6.*u*(1.-u)*slope/(10.*scale));
   table[r]=Sample{float(g),float((dg-g)*inv*inv)};
  }
  return true;
 }
};

struct Field {
 enum { Capacity=16, Tile=2*Wave::Limit, Guard=45 };
 struct PointSample {float nx,ny,xx,xy,yy;};
 Wave waves[Capacity];
 int count=0;
 void add(int x,int y,double age,double scale,const Parameters &params){
  if(count<Capacity&&waves[count].prepare(x,y,age,scale,params))++count;
 }
 // 8-bit fixed-point bilinear filter. Source and destination are separate,
 // so neither the inner wake nor one side of a letter can feed back.
 static unsigned lerpRGB(unsigned a,unsigned b,unsigned k){
  const unsigned rb=0x00ff00ff,g=0x0000ff00;
  return ((((a&rb)*(256-k)+(b&rb)*k+0x00800080)>>8)&rb)|
         ((((a&g)*(256-k)+(b&g)*k+0x00008000)>>8)&g);
 }
 static unsigned sample(const unsigned *src,int stride,int w,int h,float x,float y){
  x=std::max(0.f,std::min(x,float(w-1)));y=std::max(0.f,std::min(y,float(h-1)));
  int ix=std::min(int(x),w-2),iy=std::min(int(y),h-2);
  unsigned u=unsigned((x-ix)*256.f+.5f),v=unsigned((y-iy)*256.f+.5f);
  const unsigned *p=src+iy*stride+ix;
  return lerpRGB(lerpRGB(p[0],p[1],u),lerpRGB(p[stride],p[stride+1],u),v);
 }
 // Project a vertical ray through the *combined* normal. With eta=1/1.333
 // the displacement at grazing incidence is bounded by 42.4 px. The guard
 // includes a bilinear neighbour even when many clicks coincide.
 static unsigned refract(const PointSample &p,const unsigned *src,int stride,int w,int h,
                         int x,int y,bool layer){
  const float eta=1.f/1.333f,q=1.f-eta*eta;
  float n2=p.nx*p.nx+p.ny*p.ny;
  float root=sqrtf(1.f+q*n2);
  float gain=48.f*q/(1.f+eta*root);
  // det(dUV/dXY) of the Snell mapping measures local ray concentration.
  // Keep the mixed derivative: crossing fronts also focus off their axes.
  float k=eta*gain/(48.f*root);
  float along=p.nx*p.nx*p.xx+2.f*p.nx*p.ny*p.xy+p.ny*p.ny*p.yy;
  float trace=gain*(p.xx+p.yy-k*along);
  float det=gain*gain*(1.f-k*n2)*(p.xx*p.yy-p.xy*p.xy);
  float focus=trace-det;
  // Cancellation must clear opacity too, even if both sources are strong.
  float power=std::min(1.f,48.f*(.88f*n2+.16f*focus*focus));
  if(power<.001f)return layer?0:src[y*stride+x];
  float lit=(-.53f*p.nx-.85f*p.ny)/sqrtf(1.f+n2);
  float exposure=.19f*focus/(1.f+.18f*fabsf(focus))+.23f*lit;
  unsigned color=sample(src,stride,w,h,x-gain*p.nx,y-gain*p.ny);
  unsigned shade=exposure>0.f?0x00f5fbff:0x00092039;
  unsigned bent=lerpRGB(color,shade,unsigned(std::min(.38f,fabsf(exposure))*256.f+.5f));
  unsigned alpha=unsigned(255.f*power*(2.f-power)+.5f);
  unsigned weight=alpha+(alpha>>7);
  if(layer)return (alpha<<24)|lerpRGB(0,bent,weight);
  return 0xff000000|lerpRGB(src[y*stride+x],bent,weight);
 }
 // left/top give the screen position of both buffers' origin. The desktop
 // layer starts transparent, the preview starts with the pristine source.
 // Accumulate signed gradients and curvatures one scanline at a time.
 void draw(const unsigned *src,int stride,int w,int h,int left,int top,
           unsigned *dst,int pitch,bool layer)const{
  if(!count||w<2||h<2)return;
  PointSample row[Tile+2*Guard];
  int first=h,last=0;
  for(int i=0;i<count;i++){
   const Wave &a=waves[i];
   first=std::min(first,a.y-top-a.outer+1);
   last=std::max(last,a.y-top+a.outer);
  }
  for(int y=std::max(0,first);y<std::min(h,last);y++){
   for(int start=0;start<w;start+=Tile+2*Guard){
    int end=std::min(w,start+Tile+2*Guard);
    int lo=end,hi=start;
    for(int i=0;i<count;i++){
     const Wave &a=waves[i];
     int dy=y+top-a.y,cx=a.x-left;
     if(dy<=-a.outer||dy>=a.outer||cx+a.outer<=start||cx-a.outer>=end)continue;
     int yy=dy*dy,inside=a.inner*a.inner;
     int reach=int(sqrtf(float(a.outer*a.outer-1-yy)));
     int l=std::max(start,cx-reach),r=std::min(end,cx+reach+1);
     if(l>=r)continue;
     if(lo>=hi){
      std::fill(row+(l-start),row+(r-start),PointSample{});
     }else{
      if(l<lo)std::fill(row+(l-start),row+(lo-start),PointSample{});
      if(r>hi)std::fill(row+(hi-start),row+(r-start),PointSample{});
     }
     lo=std::min(lo,l);hi=std::max(hi,r);
     for(int x=l;x<r;x++){
      int dx=x-cx,r2=dx*dx+yy;
      if(r2<inside)continue;
      float radius=sqrtf(float(r2));
      int j=int(radius);
      float d=radius-j;
      const Wave::Sample &b=a.table[j],&c=a.table[j+1];
      float g=b.radial+d*(c.radial-b.radial);
      float k=b.anisotropy+d*(c.anisotropy-b.anisotropy);
      PointSample &p=row[x-start];
      p.nx+=dx*g;p.ny+=dy*g;
      p.xx+=g+k*(dx*dx);p.xy+=k*(dx*dy);p.yy+=g+k*yy;
     }
    }
    for(int x=lo;x<hi;x++){
     const PointSample &p=row[x-start];
     if(p.nx==0.f&&p.ny==0.f&&p.xx==0.f&&p.xy==0.f&&p.yy==0.f)continue;
     dst[y*pitch+x]=refract(p,src,stride,w,h,x,y,layer);
    }
   }
  }
 }
};
} // namespace water
#if defined(__GNUC__) && defined(__i386__)
#pragma GCC pop_options
#endif
