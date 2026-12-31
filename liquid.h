#pragma once
#include "shape.h"

// The desktop and the settings preview supply the same BGRA view. origin is
// the atlas position of pixel (0,0) of the cursor, not the pointer hotspot.
struct GlassRGB {
 float r,g,b;
 GlassRGB(float r=0,float g=0,float b=0):r(r),g(g),b(b){}
 explicit GlassRGB(const BYTE *p):r(p[2]),g(p[1]),b(p[0]){}
 GlassRGB operator+(GlassRGB c)const{return GlassRGB(r+c.r,g+c.g,b+c.b);}
 GlassRGB operator*(float f)const{return GlassRGB(r*f,g*f,b*f);}
 float luminance()const{return (.213f*r+.715f*g+.072f*b)/255.f;}
 static DWORD channel(float n){return (DWORD)min(255.f,max(0.f,n+.5f));}
 DWORD rgba(float alpha)const{
  DWORD a=channel(alpha*255.f);
  return a?(a<<24)|(channel(r)<<16)|(channel(g)<<8)|channel(b):0;
 }
};
// Pair adjacent Gaussian weights into a bilinear lookup. Keep the center
// sample and use symmetric taps to avoid drifting when the blur changes.
struct GlassFilter {
 int n;
 float offset[7],weight[7];
 explicit GlassFilter(float sigma):n(1){
  offset[0]=0;weight[0]=1;
  if(sigma<.2f)return;
  float norm=1.f,exponent=-.5f/(sigma*sigma);
  for(int i=1;i<6;i+=2){
   float a=expf(exponent*i*i),b=expf(exponent*(i+1)*(i+1)),pair=a+b;
   if(pair<.001f)break;
   offset[n]=i+b/pair;offset[n+1]=-offset[n];
   weight[n]=weight[n+1]=pair;n+=2;norm+=2*pair;
  }
  for(int i=0;i<n;i++)weight[i]/=norm;
 }
};
struct GlassImage {
 const BYTE *pixels;
 int w,h,ox,oy;
 GlassImage(const void *data=NULL,int width=0,int height=0,int x=0,int y=0)
  :pixels(static_cast<const BYTE*>(data)),w(width),h(height),ox(x),oy(y){}
 GlassRGB at(float x,float y)const{
  x=max(0.f,min(float(w-1),x));y=max(0.f,min(float(h-1),y));
  int ix=min(int(x),w-2),iy=min(int(y),h-2);
  float fx=x-ix,fy=y-iy;
  const BYTE *a=pixels+(iy*w+ix)*4,*b=a+w*4;
  return (GlassRGB(a)*(1-fx)+GlassRGB(a+4)*fx)*(1-fy)
        +(GlassRGB(b)*(1-fx)+GlassRGB(b+4)*fx)*fy;
 }
 GlassRGB sample(float x,float y,const GlassFilter &filter,float dx,float dy)const{
  GlassRGB c;
  for(int j=0;j<filter.n;j++){
   GlassRGB row;
   for(int i=0;i<filter.n;i++)
    row=row+at(x+filter.offset[i],y+filter.offset[j])*filter.weight[i];
   c=c+row*filter.weight[j];
  }
  // A small wavelength-dependent displacement only along the surface normal.
  if(dx*dx+dy*dy>.002f){
   GlassRGB center=at(x,y);
   c.r+=.16f*(at(x+dx,y+dy).r-center.r);
   c.b+=.16f*(at(x-dx,y-dy).b-center.b);
  }
  return c;
 }
};

struct EdgeField {
 float distance[N*N];
 static float sat(float x){return min(1.f,max(0.f,x));}
 static float ease(float x){x=sat(x);return x*x*(3.f-2.f*x);}
 static float sq(float x){return x*x;}
 // Integrated unit pixel convolved with a compact tent along the edge
 // normal. Differences of this same integral give the areas of adjacent
 // bands, even when a highlight is narrower than a physical pixel.
 static float edgeIntegral(float d){
  if(d<=-1.30f)return 0.f;
  if(d>=1.30f)return 1.f;
  float x=1.30f-fabsf(d),a=max(0.f,x-.80f),b=max(0.f,x-1.f);
  float tail=(x*x*x-2.f*a*a*a-b*b*b)/(6.f*.80f*.80f);
  return d<0.f?tail:1.f-tail;
 }
 // A shallow edge can give exactly half coverage over several pixels on
 // the eight scanlines. Resolve the side at the pixel center in that band.
 static bool insideAt(const Draw &draw,int x,int y){
  bool inside=false;
  for(int i=0,j=Draw::P-1;i<Draw::P;j=i++){
   const V &a=draw.points[j],&b=draw.points[i];
   if((a.y>y)!=(b.y>y)&&x<a.x+(y-a.y)*(b.x-a.x)/(b.y-a.y))inside=!inside;
  }
  return inside;
 }
 // Seed the narrow rim directly from the final path at pixel centers.
 // Quantized inside/outside neighbors otherwise put a seam in the highlight.
 void seedRim(const Draw &draw,const Mask &raw,int x0,int y0,int x1,int y1){
  for(int y=y0;y<=y1;y++)fill(distance+y*N+x0,distance+y*N+x1+1,256.f);
  for(int i=0;i<Draw::P;i++){
   V p=draw.points[i],q=draw.points[(i+1)%Draw::P];
   float ax=float(p.x+raw.hx),ay=float(p.y+raw.hy);
   float bx=float(q.x+raw.hx),by=float(q.y+raw.hy);
   float vx=bx-ax,vy=by-ay,inv=1.f/max(1.e-12f,vx*vx+vy*vy);
   int l=max(x0,int(ceilf(min(ax,bx)-2.f))),r=min(x1,int(floorf(max(ax,bx)+2.f)));
   int t=max(y0,int(ceilf(min(ay,by)-2.f))),b=min(y1,int(floorf(max(ay,by)+2.f)));
   for(int y=t;y<=b;y++)for(int x=l;x<=r;x++){
    float a=x-ax,c=y-ay,u=sat((a*vx+c*vy)*inv);
    float d2=sq(a-u*vx)+sq(c-u*vy);
    if(d2<=4.f)distance[y*N+x]=min(distance[y*N+x],d2);
   }
  }
 }
};

struct LiquidLens : EdgeField {
 struct Ray {
  int k;
  float dx,dy,opacity,edge,light,rimLight,shade,blurMix,fringe;
 };
 Ray rays[N*N];
 Mask geometry,base;
 int count=0;
 double lastWidth=-1.;
 bool lastOutline=false;
 static void put(Mask &m,int k,DWORD pixel){
  m.b[k]=pixel;
  if((pixel>>24)>=128)m.a[k/8]&=~(128>>(k&7));
 }
 void prepare(const Draw &draw,const Mask &raw,double width,bool outline){
  if(lastWidth==width&&lastOutline==outline&&raw.same(geometry))return;
  geometry=raw;lastWidth=width;lastOutline=outline;count=0;
  base.clear();base.hx=raw.hx;base.hy=raw.hy;
  const unsigned short *cov=draw.coverage;
  const int full=SUB*DX,half=full/2;
  const float diag=1.41421356f;
  int left=N,top=N,right=0,bottom=0;
  for(int k=0;k<N*N;k++){
   if(cov[k]){
    int x=k%N,y=k/N;
    left=min(left,x);right=max(right,x);top=min(top,y);bottom=max(bottom,y);
   }else if(raw.b[k]){
    // Ripple pixels are outside the body and do not belong to the lens.
    put(base,k,((raw.b[k]&255)<<24)|0xf4f8ff);
   }
  }
  if(right<left)return;
  const int radius=max(3,min(10,int(width*.155+.5)));
  const int margin=radius+5;
  int x0=max(0,left-margin),x1=min(N-1,right+margin);
  int y0=max(0,top-margin),y1=min(N-1,bottom+margin);
  seedRim(draw,raw,x0,y0,x1,y1);
  for(int y=y0;y<=y1;++y)for(int x=x0;x<=x1;++x){
   int k=y*N+x;
   float d=distance[k]<=4.f?sqrtf(distance[k]):256.f;
   if(x>x0)d=min(d,distance[k-1]+1);
   if(y>y0){
    d=min(d,distance[k-N]+1);
    if(x>x0)d=min(d,distance[k-N-1]+diag);
    if(x<x1)d=min(d,distance[k-N+1]+diag);
   }
   distance[k]=d;
  }
  for(int y=y1;y>=y0;--y)for(int x=x1;x>=x0;--x){
   int k=y*N+x;
   float d=distance[k];
   if(x<x1)d=min(d,distance[k+1]+1);
   if(y<y1){
    d=min(d,distance[k+N]+1);
    if(x>x0)d=min(d,distance[k+N-1]+diag);
    if(x<x1)d=min(d,distance[k+N+1]+diag);
   }
   distance[k]=d;
  }
  for(int y=y0;y<=y1;++y)for(int x=x0;x<=x1;++x){
   int k=y*N+x;
   bool inside=cov[k]>=half;
   if(distance[k]<.09f)inside=insideAt(draw,x-raw.hx,y-raw.hy);
   if(!inside)distance[k]=-distance[k];
  }
  const float size=float(width),bevel=max(1.8f,min(5.5f,size*.084f));
  const float border=outline?.84f:.36f,highlight=outline?.82f:.74f;
  for(int y=max(0,top-2);y<=min(N-1,bottom+2);++y)
   for(int x=max(0,left-2);x<=min(N-1,right+2);++x){
    int k=y*N+x;float d=distance[k];
    // Use one signed-distance footprint for glass, reflection and outline.
    // A pixel just outside the path can still see part of the reflection.
    if(base.b[k]||d<=-1.30f-border)continue;
    float body=edgeIntegral(d);
    float fringe=max(0.f,edgeIntegral(d+border)-body)*(outline?.76f:.40f);
    if(body<=0.f){
     if(fringe>0.f)put(base,k,GlassRGB(10,16,31).rgba(fringe));
     continue;
    }
    // Wide derivatives suppress seams along the medial axis. A smaller
    // derivative preserves the direction of thin silhouettes at the rim.
    float gx=(distance[y*N+min(x1,x+radius)]-distance[y*N+max(x0,x-radius)])/(2*radius);
    float gy=(distance[min(y1,y+radius)*N+x]-distance[max(y0,y-radius)*N+x])/(2*radius);
    float nx=(distance[y*N+min(x1,x+1)]-distance[y*N+max(x0,x-1)])*.5f;
    float ny=(distance[min(y1,y+1)*N+x]-distance[max(y0,y-1)*N+x])*.5f;
    float rim=sat((body-edgeIntegral(d-highlight))/body);
    float lip=1.f-ease(d/bevel);
    float gradx=gx+.26f*lip*nx,grady=gy+.26f*lip*ny;
    float depth=1.f-ease(d/max(3.f,.44f*size));
    float strength=min(size*.245f,16.f)*(.23f+.77f*depth)/max(1.f,sqrtf(sq(gradx)+sq(grady)));
    float lx=nx*.70f+gx*.30f,ly=ny*.70f+gy*.30f;
    float light=(.51f*lx+.86f*ly)/max(.3f,sqrtf(lx*lx+ly*ly));
    float sun=sat(light),bounce=sat(-light);
    float focus=1.f-ease(fabsf(d-bevel*.53f)/(bevel*.5f));
    Ray &r=rays[count++];
    r.k=k;r.dx=gradx*strength;r.dy=grady*strength;
    r.opacity=body;r.fringe=fringe;r.edge=rim;
    r.blurMix=ease((d-.35f)/1.55f);
    r.light=sat(.035f+lip*.13f*sq(sun)+focus*.17f*sq(bounce));
    r.rimLight=sat(r.light+.40f+.56f*sq(sun)+.36f*sq(sq(bounce)));
    r.shade=sat(.035f+lip*(.065f+.14f*bounce)+.08f*focus*sun);
   }
 }
 // The input mask is still uncolored. Generate one straight-alpha cursor
 // image for Windows, or a preview using the identical ray map.
 void apply(const Draw &draw,Mask &frame,double width,bool outline,
            const GlassImage &image,int refraction,int blur){
  prepare(draw,frame,width,outline);
  frame=base;
  float amount=refraction*.01f;
  GlassFilter filter(blur*.01f*min(3.f,float(width)*.078f));
  for(int i=0;i<count;++i){
   const Ray &r=rays[i];
   int x=image.ox+r.k%N,y=image.oy+r.k/N;
   float dx=r.dx*amount,dy=r.dy*amount;
   bool live=image.pixels&&image.w>1&&image.h>1&&x>=0&&y>=0&&x<image.w&&y<image.h;
   GlassRGB c(165,187,212);
   if(live){
    // Keep the refracted position even at the rim. Confine diffusion and
    // chromatic dispersion to the interior of the lens.
    if(r.blurMix>0.f)c=image.sample(x+dx,y+dy,filter,dx*.076f,dy*.076f);
    if(r.blurMix<1.f)c=c*r.blurMix+image.at(x+dx,y+dy)*(1.f-r.blurMix);
   }
   float lum=c.luminance();
   c=c*1.09f+GlassRGB(1,1,1)*(-.09f*lum*255.f);
   const GlassRGB white(248,252,255);
   GlassRGB interior=c*((1.f-r.shade)*(1.f-r.light))+white*r.light;
   if(r.edge<=0.f&&r.fringe<=0.f){
    put(frame,r.k,interior.rgba(live?.96f:.31f));
    continue;
   }
   // Shade each band before filtering, so a bright glint and a dark rim
   // sharing one pixel cannot alternately erase each other as the edge moves.
   float shade=r.shade+(outline?.38f:.235f)*lum;
   float sheen=sat(r.rimLight+.18f*(1.f-lum));
   GlassRGB reflection=c*((1.f-shade)*(1.f-sheen))+white*sheen;
   float inner=r.opacity*(1.f-r.edge)*(live?.96f:.31f);
   float glint=r.opacity*r.edge*(live?.96f:.92f);
   float alpha=inner+glint+r.fringe;
   if(alpha<=0.f)continue;
   GlassRGB sum=interior*inner+reflection*glint+GlassRGB(10,16,31)*r.fringe;
   put(frame,r.k,(sum*(1.f/alpha)).rgba(alpha));
  }
 }
};
