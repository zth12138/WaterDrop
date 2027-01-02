#pragma once
#include "shape.h"

#if defined(__GNUC__) && defined(__i386__)
// Keep conversions in registers on the x86 build, including the hot
// bilinear and Gaussian loops. Windows 10 and newer require SSE2.
#pragma GCC push_options
#pragma GCC target("sse2,fpmath=sse")
#endif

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
// Flat center band shared by the preview and the pre-refraction check.
struct GlassReference {
 enum { Red=105,Green=167,Blue=227 };
 static bool matches(DWORD color){
  return abs(int((color>>16)&255)-Red)<=4&&abs(int((color>>8)&255)-Green)<=4&&abs(int(color&255)-Blue)<=4;
 }
};
struct GlassImage {
 const BYTE *pixels;
 int w,h,ox,oy;
 float sx,sy; // source pixels per desktop pixel for wide lighting probes
 GlassImage(const void *data=NULL,int width=0,int height=0,int x=0,int y=0,float scaleX=1.f,float scaleY=1.f)
  :pixels(static_cast<const BYTE*>(data)),w(width),h(height),ox(x),oy(y),sx(scaleX),sy(scaleY){}
 GlassRGB at(float x,float y)const{
  x=max(0.f,min(float(w-1),x));y=max(0.f,min(float(h-1),y));
  int ix=min(int(x),w-2),iy=min(int(y),h-2);
  float fx=x-ix,fy=y-iy;
  const BYTE *a=pixels+(iy*w+ix)*4,*b=a+w*4;
  return (GlassRGB(a)*(1-fx)+GlassRGB(a+4)*fx)*(1-fy)
        +(GlassRGB(b)*(1-fx)+GlassRGB(b+4)*fx)*fy;
 }
};

// Separable Gaussian evaluated only at source texels reached by the
// refracted rays. Reuse both passes across neighboring rays, then perform
// one bilinear lookup, including at fractional positions during motion.
struct GlassBlur {
 enum { Radius=6,MaxBend=16,Pad=MaxBend+Radius+2,Side=N+2*Pad };
 DWORD rows[Side*Side]={},result[Side*Side]={};
 int radius=0;
 float weights[Radius+1];
 void begin(float sigma){
  radius=0;
  if(sigma<.2f)return;
  float total=1.f;
  weights[0]=1.f;
  for(int i=1;i<=Radius;i++){
   float w=expf(-.5f*i*i/(sigma*sigma));
   if(w<.001f)break;
   weights[i]=w;total+=2.f*w;radius=i;
  }
  for(int i=0;i<=radius;i++)weights[i]/=total;
 }
 void clear(){
  if(!radius)return;
  memset(rows,0,sizeof(rows));memset(result,0,sizeof(result));
 }
 static GlassRGB rgb(const DWORD &pixel){
  return GlassRGB(reinterpret_cast<const BYTE*>(&pixel));
 }
 GlassRGB pixel(const GlassImage &im,int x,int y){
  int k=(y+Pad)*Side+x+Pad;
  if(result[k])return rgb(result[k]);
  GlassRGB column;
  for(int j=-radius;j<=radius;j++){
   DWORD &cached=rows[k+j*Side];
   if(!cached){
    const BYTE *line=im.pixels+4*im.w*max(0,min(im.h-1,im.oy+y+j));
    GlassRGB value;
    for(int i=-radius;i<=radius;i++)
     value=value+GlassRGB(line+4*max(0,min(im.w-1,im.ox+x+i)))*weights[abs(i)];
    cached=value.rgba(1.f);
   }
   column=column+rgb(cached)*weights[abs(j)];
  }
  result[k]=column.rgba(1.f);
  return rgb(result[k]);
 }
 GlassRGB sample(const GlassImage &im,int x,int y,float dx,float dy,float mix){
  float u=x+dx,v=y+dy;
  float tx=im.ox+u,ty=im.oy+v;
  GlassRGB center=im.at(tx,ty),c=center;
  if(mix<=0.f)return center;
  if(radius){
   int ix=int(floorf(u)),iy=int(floorf(v));
   float fx=u-ix,fy=v-iy;
   GlassRGB a=pixel(im,ix,iy),b=pixel(im,ix+1,iy);
   GlassRGB d=pixel(im,ix,iy+1),e=pixel(im,ix+1,iy+1);
   c=(a*(1.f-fx)+b*fx)*(1.f-fy)+(d*(1.f-fx)+e*fx)*fy;
  }
  // Weak dispersion follows the refracted ray, never the outside contour.
  float rx=dx*.076f,ry=dy*.076f;
  if(rx*rx+ry*ry>.002f){
   c.r+=.16f*(im.at(tx+rx,ty+ry).r-center.r);
   c.b+=.16f*(im.at(tx-rx,ty-ry).b-center.b);
  }
  return c*mix+center*(1.f-mix);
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

// Sample incident light in screen space. The sharp patch contributes nearby
// colors, the lower-resolution surround contributes whole window faces.
// Integrate squared channel values so a small bright source still registers.
struct GlassLighting {
 enum { Sectors=24,Sub=3 };
 struct Light {
  // Highlights use a light's hue. Fresnel reflection needs the actual
  // radiance too, since even a grazing surface reflects black in the dark.
  GlassRGB color,environment;
  float energy,reach;
  Light mix(const Light &b,float f)const{
   return Light{color*(1.f-f)+b.color*f,environment*(1.f-f)+b.environment*f,
                energy+(b.energy-energy)*f,reach+(b.reach-reach)*f};
  }
 };
 Light bins[Sectors];
 struct Direction {float x,y;};
 Direction dirs[Sectors*Sub];
 // Weak, stylized thin-film reflection. Cache the wavelength response
 // versus incidence angle instead of evaluating cosines per cursor pixel.
 GlassRGB film[65];
 GlassRGB coating(float slope)const{
  float index=64.f*EdgeField::sat(slope);
  int i=min(63,int(index));
  return film[i]*(1.f-(index-i))+film[i+1]*(index-i);
 }
 GlassLighting(){
  for(int i=0;i<=64;i++){
   double sinT=i/(64.*1.37);
   double phase=4.*PI*1.37*620.*sqrt(1.-sinT*sinT);
   film[i]=GlassRGB(-18.f*cos(phase/650.),-18.f*cos(phase/540.),-18.f*cos(phase/455.));
  }
  for(int i=0;i<Sectors*Sub;i++){
   double a=2.*PI*(i-1)/(Sectors*Sub);
   dirs[i]=Direction{float(cos(a)),float(sin(a))};
  }
 }
 static GlassRGB power(GlassRGB c){
  return GlassRGB(c.r*c.r,c.g*c.g,c.b*c.b)*(1.f/(255.f*255.f));
 }
 static float intensity(GlassRGB c){
  return .65f*(.213f*c.r+.715f*c.g+.072f*c.b)+.35f*max(c.r,max(c.g,c.b));
 }
 static GlassRGB probe(const GlassImage &im,float x,float y,Direction v,float radius){
  return power(im.at((im.ox+x+v.x*radius+.5f)*im.sx-.5f,(im.oy+y+v.y*radius+.5f)*im.sy-.5f));
 }
 void read(const GlassImage &nearby,const GlassImage &wide,float x,float y,float size){
  const bool live=nearby.pixels&&nearby.w>1&&nearby.h>1;
  const bool distant=live&&wide.pixels&&wide.w>1&&wide.h>1;
  float radius=min(62.f,size*.94f);
  float reachX=.48f*wide.w/wide.sx,reachY=.48f*wide.h/wide.sy;
  float u=(wide.ox+x)*wide.sx,v=(wide.oy+y)*wide.sy;
  // A fast movement can briefly outrun the coarse tile. Fade back to
  // local light instead of stretching a single column across the lens.
  float room=distant?EdgeField::ease(1.f+min(min(u,wide.w-u),min(v,wide.h-v))/12.f):0.f;
  GlassRGB local[Sectors],farField[Sectors];
  float mean=0.f,bright=0.f;
  for(int i=0;i<Sectors;i++){
   if(live)for(int j=0;j<Sub;j++){
    Direction dir=dirs[i*Sub+j];
    // Integrate a band, not isolated texels: crossing a line of text
    // should not flash a full-strength specular reflection.
    GlassRGB band;
    for(int n=0;n<9;n++){
     float dist=radius*(.57f+.095f*n+.024f*j);
     band=band+probe(nearby,x,y,dir,dist);
    }
    local[i]=local[i]+band*(1.f/(9*Sub));
    if(room>0.f){
     // Use the full rectangular capture, including distant windows off to
     // the left and right. Stagger radii across each angular sector.
     float range=min(reachX/max(.001f,fabsf(dir.x)),reachY/max(.001f,fabsf(dir.y)))*(.94f+.06f*(j-1));
     GlassRGB s=probe(wide,x,y,dir,range*.20f)*.20f+
                probe(wide,x,y,dir,range*.34f)*.22f+
                probe(wide,x,y,dir,range*.53f)*.22f+
                probe(wide,x,y,dir,range*.76f)*.20f+
                probe(wide,x,y,dir,range)*.16f;
     farField[i]=farField[i]+s*(1.f/Sub);
    }
   }
   farField[i]=farField[i]*room+local[i]*(1.f-room);
   float level=intensity(local[i]*.42f+farField[i]*.58f);
   mean+=level/Sectors;bright=max(bright,level);
  }
  for(int i=0;i<Sectors;i++){
   int a=(i+Sectors-1)%Sectors,b=(i+1)%Sectors;
   GlassRGB close=local[i]*.50f+(local[a]+local[b])*.25f;
   GlassRGB farColor=farField[i]*.60f+(farField[a]+farField[b])*.20f;
   GlassRGB c=close*.42f+farColor*.58f;
   float incident=intensity(c),excess=max(0.f,incident-mean);
   float peak=max(c.r,max(c.g,c.b));
   float reach=intensity(farColor)/(.02f+intensity(close)+intensity(farColor));
   // Preserve the hue of bright icons. A faint neutral softbox keeps
   // the curvature readable even against a featureless black desktop.
   GlassRGB environment=GlassRGB(sqrtf(c.r),sqrtf(c.g),sqrtf(c.b))*255.f;
   GlassRGB tint=environment*(1.f/sqrtf(.018f+peak));
   const Direction &dir=dirs[i*Sub+1];
   float sky=EdgeField::sat(-.58f*dir.x-.815f*dir.y);
   float key=.25f*EdgeField::sq(EdgeField::sq(sky))/(1.f+8.f*max(0.f,bright-mean));
   float source=EdgeField::sat(.20f*incident+excess*1.58f+.36f*max(0.f,peak-incident));
   float weight=source/(.075f+source+key);
   GlassRGB color=GlassRGB(242,249,255)*(1.f-weight)+tint*weight;
   bins[i]=Light{color,environment,EdgeField::sat(key+source),reach};
  }
 }
 Light at(float sector)const{
  int i=int(sector);
  return bins[i%Sectors].mix(bins[(i+1)%Sectors],sector-i);
 }
};

struct LiquidLens : EdgeField {
 struct Ray {
  int k;
  float dx,dy,coverage,edge,fringe,blurMix;
  float sector,slope,fresnel,focus,film;
 };
 Ray rays[N*N];
 GlassLighting lighting;
 GlassBlur diffusion;
 float dome[N*N],scratch[N*N];
 float centerX=0,centerY=0;
 // For a spherical cap u = R^2 - x^2 - y^2, so u equals the mean of
 // four neighbors at distance s plus s^2. Relax the squared height
 // inside the actual outline to smooth the ridges of the distance field.
 // Alternating axial and diagonal stencils avoid a bias on bent tails.
 static float capMean(const float *p,int s,bool diag){
  int a=diag?s*(N-1):s,b=diag?s*(N+1):s*N;
  return .25f*(p[a]+p[-a]+p[b]+p[-b])+float((diag?2:1)*s*s);
 }
 void buildDome(int x0,int y0,int x1,int y1){
  // Estimate the cross-section from the thick part of the shape. Using
  // moments instead of the maximum avoids a half-pixel jump at the center.
  float m2=0.f,m4=0.f,m6=0.f,mx=0.f,my=0.f;
  for(int y=y0;y<=y1;y++)for(int x=x0;x<=x1;x++){
   float d=distance[y*N+x];
   if(d<=0.f)continue;
   float w=d*d;
   m2+=w;m4+=w*w;m6+=w*w*w;mx+=w*x;my+=w*y;
  }
  centerX=mx/max(.001f,m2);centerY=my/max(.001f,m2);
  float radius=max(1.f,1.32f*sqrtf(m6/max(.001f,m4)));
  for(int y=y0;y<=y1;y++)for(int x=x0;x<=x1;x++){
   int k=y*N+x;
   float d=distance[k];
   dome[k]=scratch[k]=d*(2.f*radius-d);
  }
  const float steps[]={.60f,.36f,.29f,0.f};
  for(int pass=0;pass<4;pass++){
   const float *src=pass%2?scratch:dome;
   float *dst=pass%2?dome:scratch;
   bool diag=pass==1;
   for(int y=y0+1;y<y1;y++)for(int x=x0+1;x<x1;x++){
    int k=y*N+x;
    float d=distance[k];
    if(d<1.f)continue;
    int room=min(min(x-x0,x1-x),min(y-y0,y1-y));
    float step=min(float(room),max(1.f,d*steps[pass]));
    int s=int(step);
    float u=capMean(src+k,s,diag);
    if(step>s)u+=(capMean(src+k,s+1,diag)-u)*(step-s);
    dst[k]=max(0.f,u);
   }
  }
 }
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
  const int margin=5;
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
  buildDome(x0,y0,x1,y1);
  const float size=float(width);
  const float border=outline?.84f:0.f;
  for(int y=max(0,top-2);y<=min(N-1,bottom+2);++y)
   for(int x=max(0,left-2);x<=min(N-1,right+2);++x){
    int k=y*N+x;float d=distance[k];
    // Use one signed-distance footprint for glass, reflection and outline.
    // A pixel just outside the path can still see part of the reflection.
    if(base.b[k]||d<=-1.30f-border)continue;
    float body=edgeIntegral(d);
    // Keep subpixel coverage of the glass itself even without a keyline.
    float fringe=outline?.76f*max(0.f,edgeIntegral(d+border)-body):0.f;
    if(body<=0.f){
     if(fringe>0.f)put(base,k,GlassRGB(10,16,31).rgba(fringe));
     continue;
    }
    // The graph z=.84*sqrt(u) is highest at the core. The gradient
    // points inward; the surface normal and reflected light point out.
    int a=y*N+max(x-1,x0),b=y*N+min(x+1,x1);
    int c=max(y-1,y0)*N+x,f=min(y+1,y1)*N+x;
    float gx=.25f*(dome[a]-dome[b]),gy=.25f*(dome[c]-dome[f]);
    float radial=sqrtf(gx*gx+gy*gy);
    float h=sqrtf(max(0.f,dome[k])+.08f*radial+.04f);
    float inv=1.f/sqrtf(sq(.84f*radial)+h*h);
    float nz=h*inv,slope=.84f*radial*inv;
    float nx=.84f*gx*inv,ny=.84f*gy*inv;
    // Refract a vertical viewing ray (air to water, n=1.333). A small
    // virtual gap to the desktop keeps the edge bend perceptible.
    const float eta=1.f/1.333f;
    float bend=sqrtf(1.f-eta*eta*(1.f-nz*nz))-eta*nz;
    float radius=min(size*.49f,sqrtf(radial*radial+h*h));
    float travel=min(float(GlassBlur::MaxBend),(.84f*h+.54f*radius)*bend/(eta+nz*bend));
    Ray &r=rays[count++];
    r.k=k;r.dx=-nx*travel;r.dy=-ny*travel;
    r.coverage=body;r.fringe=fringe;
    r.edge=outline?sat((body-edgeIntegral(d-.82f))/body):0.f;
    r.blurMix=ease((d-.30f)/1.55f)*(.66f+.34f*slope);
    float angle=radial>.0001f?atan2f(ny,nx)*(GlassLighting::Sectors/float(2.*PI)):0.f;
    r.sector=angle<0.f?angle+GlassLighting::Sectors:angle;
    r.slope=slope;
    float grazing=1.f-nz;
    r.fresnel=.0204f+.9796f*sq(sq(grazing))*grazing;
    // Screen-space caustic: the opposite flank concentrates incident
    // light in a crescent that moves inward as the section thickens.
    float focus=max(1.2f,.16f*radius);
    r.focus=ease(1.f-fabsf(d-focus)/max(1.22f,.105f*radius))*ease(slope*1.6f);
    r.film=ease((slope-.45f)*2.4f)*ease(d+.25f);
   }
 }
 // The input mask is still uncolored. Generate one straight-alpha cursor
 // image for Windows, or a preview using the identical ray map.
 void apply(const Draw &draw,Mask &frame,double width,bool outline,
            const GlassImage &image,int refraction,int blur,const GlassImage &wide=GlassImage(),
            float transmission=1.f){
  prepare(draw,frame,width,outline);
  frame=base;
  if(!count)return;
  lighting.read(image,wide,centerX,centerY,float(width));
  float amount=sat(refraction*.01f);
  diffusion.begin(blur*.01f*min(3.f,float(width)*.078f));
  for(int i=0;i<count;++i){
   const Ray &r=rays[i];
   float dx=r.dx*amount,dy=r.dy*amount;
   // GlassImage::at and the blur kernel clamp their source taps. Use the
   // edge texel when a fast tail outruns the patch, not a different alpha.
   bool live=image.pixels&&image.w>1&&image.h>1;
   float availability=live?transmission:0.f;
   GlassRGB c(165,187,212);
   if(live){
    GlassRGB through=diffusion.sample(image,r.k%N,r.k/N,dx,dy,r.blurMix);
    c=availability>=1.f?through:through*availability+c*(1.f-availability);
   }
   float lum=c.luminance();
   c=c*1.075f+GlassRGB(1,1,1)*(-.075f*lum*255.f);
   GlassLighting::Light face=lighting.at(r.sector);
   GlassLighting::Light back=lighting.at(r.sector+GlassLighting::Sectors*.5f);
   // Mirror lobe near the half-vector between eye and environment.
   // More distant sources appear closer to the horizon.
   float offset=r.slope-(.47f+.20f*face.reach);
   float glintBand=ease(1.f-fabsf(offset)/.195f);
   float specular=face.energy*(.53f*glintBand+.17f*ease(1.f-fabsf(offset)/.39f));
   float caustic=back.energy*r.focus*(.12f+.52f*amount);
   float side=sq(r.slope);
   // Light from the facing side lifts the slope. Equal illumination on
   // both sides leaves only a faint depth cue on a white background.
   float relief=1.f-.85f*sat(face.energy-back.energy);
   float absorption=.40f*(.024f+side*(.085f+.19f*lum+.075f*back.energy)*relief);
   // Reflect the environment at its sampled brightness. The additional
   // glint and film tint both fade with the light in this direction.
   float glintStrength=sat(specular+side*face.energy*(.12f+.36f*r.fresnel));
   GlassRGB tint=lighting.coating(r.slope)*(r.film*face.energy);
   GlassRGB surface=face.color+tint;
   GlassRGB reflected=live?face.environment+tint:c;
   GlassRGB interior=c*((1.f-absorption)*(1.f-r.fresnel))+reflected*r.fresnel;
   interior=interior*(1.f-glintStrength)+surface*glintStrength;
   interior=interior*(1.f-caustic)+back.color*caustic;
   // Straight alpha needs the covered fraction even without a keyline.
   // Keep RGB unscaled so Windows and the preview blend the edge only once.
   float bodyAlpha=r.coverage*(.96f-.28f*(1.f-availability)*(1.f-r.fresnel));
   if(r.edge<=0.f&&r.fringe<=0.f){
    put(frame,r.k,interior.rgba(bodyAlpha));
    continue;
   }
   // Only explicit contrast enhancement adds a light/dark edge pair.
   float shade=.46f*lum+.08f;
   float sheen=sat(.26f+.52f*face.energy+.30f*r.fresnel+.18f*(1.f-lum));
   GlassRGB reflection=c*((1.f-shade)*(1.f-sheen))+surface*sheen;
   float inner=bodyAlpha*(1.f-r.edge);
   float glint=r.coverage*r.edge*(.92f+.04f*availability);
   float alpha=inner+glint+r.fringe;
   if(alpha<=0.f)continue;
   GlassRGB sum=interior*inner+reflection*glint+GlassRGB(10,16,31)*r.fringe;
   put(frame,r.k,(sum*(1.f/alpha)).rgba(alpha));
  }
  diffusion.clear();
 }
};
#if defined(__GNUC__) && defined(__i386__)
#pragma GCC pop_options
#endif
