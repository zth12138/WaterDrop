#include "shape.h"
#include "liquid.h"
#include "invert.h"
#include "water_wave.h"
#include <vector>
// Same scanline, same input RGB. The left corner is intentionally empty:
// it is occupied by Windows' own pointer when the user points at it.
static V comparisonPlate(unsigned *pixels,int width,int height,double size){
 int y0=int(round(.50*height-size*.5));
 int xs[]={int(round(.265*width-size*.5)),int(round(.735*width-size*.5))};
 for(int y=0;y<height;y++){
  double f=(y+.5)/height;
  double up=1.-smooth((f-.12)/.26),down=smooth((f-.61)/.31);
  double band=(y-y0)/max(1.,size);
  double line=smooth((1.7-fabs(band-.33)*size)/1.1);
  double dark=smooth((1.7-fabs(band-.72)*size)/1.1);
  GlassRGB c=GlassRGB(GlassReference::Red,GlassReference::Green,GlassReference::Blue)*(1.f-float(up+down))+GlassRGB(216,235,251)*float(up)+GlassRGB(19,39,71)*float(down);
  c=c*float(1.-line*.68-dark*.78)+GlassRGB(245,251,255)*float(line*.68)+GlassRGB(20,54,113)*float(dark*.78);
  fill(pixels+y*width,pixels+(y+1)*width,c.rgba(1.f));
 }
 int arm=max(8,int(round(width*.025))),stroke=max(1,int(round(width*.0035)));
 for(int x:xs)for(int j=0;j<arm;j++)for(int i=0;i<arm;i++){
  int xx=x+i,yy=y0+j;
  if((i<stroke||j<stroke)&&xx>=0&&yy>=0&&xx<width&&yy<height)pixels[yy*width+xx]=0xffffffff;
 }
 return V(xs[1],y0);
}
// Render the demonstration with the same geometry and compositing as the cursor.
extern "C" __declspec(dllexport) int preview(unsigned *pixels,int width,int height,int *v,double t,double dt,double dpi,int mode) {
 // Mode 5 retains 5.54 defaults for clients with a shorter state array.
 // Mode 7 demonstrates interference. Mode 8 additionally supplies actual
 // preview clicks after the 42 standard settings, in physical stage pixels.
 bool pair=mode==7,manual=mode==8;
 bool customWave=mode==6||pair||manual;
 bool ripple=mode==5||customWave;
 if(ripple)mode=2;
 static Motion m;
 static Draw d;
 static Mask frame;
 static LiquidLens glass;
 static AlphaInverse alphaInverse;
 static V cursor;
 double previewScale=width/(420.*max(.5,dpi));
 if(t<=0){m=Motion();cursor=V(width*.28,height*.56);d.exposure.reset();}
 if(mode==9){
  cursor=comparisonPlate(pixels,width,height,v[11]*previewScale);
  m.reset(cursor);
 }
 water::Parameters params;
 if(customWave)params=water::Parameters(max(50,min(200,v[39])),max(50,min(250,v[40])),max(10,min(200,v[41])));
 double scale=water::sizeFor(v[11])*previewScale;
 const double first=.035,second=.205;
 V a0(width*.28,height*.56),a1=a0;
 int taps=manual?max(0,min(int(water::Field::Capacity),v[42])):0;
 double tapped=first;
 if(pair){
  double span=min(width*.48,114.*scale*params.range*.01);
  a1=a0+V(span,-.22*span);
  double u=water::ease((t-.096)/.105)-water::ease((t-.59)/.30);
  cursor=a0+(a1-a0)*u+V(0,-.32*span*u*(1.-u));
 }else if(taps){
  const int *hit=v+43+7*(taps-1);
  cursor=V(hit[0],hit[1]);tapped=hit[2]*.001;
  if((cursor-m.prev).mag()>.5)m.reset(cursor);
 }
 bool animate=mode==1||mode==3||mode==4;
 bool expose=v[5]==0&&v[29]&&animate;
 auto advance=[&](bool down,double elapsed){
  m.update(cursor,down,elapsed,v[3],v[8]*previewScale,v[9]*previewScale,v[10],v[6],v[15],v[11]*previewScale,v[30],previewScale);
 };
 // Trace a large square, then a diagonal and a Z-shaped return route.
 // Each segment has a short human-like ease-in/ease-out and a visible corner pause.
 if(mode==1){
  const double start=.08,edgeTime=.105,cornerPause=.045,gap=.04;
  double half=min(width*.36,height*.25);
  V a(width*.5-half,height*.54-half),b(width*.5+half,height*.54-half);
  V c(width*.5+half,height*.54+half),d(width*.5-half,height*.54+half);
  V squareFrom[4]={a,b,c,d},squareTo[4]={b,c,d,a};
  V zFrom[5]={a,c,b,d,c},zTo[5]={c,b,d,c,a};
  double squareTime=4.*(edgeTime+cornerPause);
  double elapsed=t-start;
  cursor=a;
  if(elapsed>=0&&elapsed<squareTime){
   double phase=elapsed/(edgeTime+cornerPause);
   int edge=min(3,(int)phase);
   double within=phase-edge;
   double u=min(1.,within*(edgeTime+cornerPause)/edgeTime);
   if(within*(edgeTime+cornerPause)>=edgeTime)u=1.;
   const double ramp=.16;
   if(u<ramp){double x=u/ramp;u=ramp*x*x*(2.-x);}
   else if(u>1.-ramp){double x=(1.-u)/ramp;u=1.-ramp*x*x*(2.-x);}
   cursor=squareFrom[edge]*(1.-u)+squareTo[edge]*u;
  }else if(elapsed>=squareTime+gap&&elapsed<squareTime+gap+5.*(edgeTime+cornerPause)){
   double phase=(elapsed-squareTime-gap)/(edgeTime+cornerPause);
   int edge=min(4,(int)phase);
   double within=phase-edge;
   double u=min(1.,within*(edgeTime+cornerPause)/edgeTime);
   if(within*(edgeTime+cornerPause)>=edgeTime)u=1.;
   const double ramp=.16;
   if(u<ramp){double x=u/ramp;u=ramp*x*x*(2.-x);}
   else if(u>1.-ramp){double x=(1.-u)/ramp;u=1.-ramp*x*x*(2.-x);}
   cursor=zFrom[edge]*(1.-u)+zTo[edge]*u;
  }
 }
 bool press=mode==2&&((t>=tapped&&t<tapped+.077)||(pair&&t>=second&&t<second+.077));

 double stepDt=max(.0001,min(.060,dt));
 V delta=cursor-m.prev;
 if(mode==1){
  double limit=StretchSettings::speedLimit(v[9])*previewScale;
  if(delta.mag()>0)cursor=m.prev+delta.limit(limit*stepDt);
 }
 if(mode==4){
  // A single stroke ending at the idle hotspot gives even a slow tail time
  // to settle fully. Sample the short stroke independently of WPF frame rate.
  V start(width*.80,height*.10),end(width*.28,height*.56);
  double rate=min(StretchSettings::speedLimit(v[9]),max(3200.,v[9]*1.25))*previewScale;
  // At high thresholds a stage-width stroke ends before the speed filter
  // catches up. Extend the run-up offstage, keeping the stopping point fixed.
  double travel=max(.14,(end-start).mag()/rate);
  start=end+(start-end).norm()*(rate*travel);
  int steps=max(1,(int)ceil(stepDt/.002));
  double sub=stepDt/steps;
  for(int i=0;i<steps;i++){
   double u=clamp1((t-(steps-1-i)*sub)/travel);
   cursor=start*(1.-u)+end*u;
   if(t<=0.||dt>.12){m.reset(cursor);break;}
   if(expose)d.exposure.sample(cursor);
   advance(false,sub);
  }
 }else if(mode==3){
  double targetSpeed=max(100.,double(v[16]));
  double targetRadius=max(10.,double(v[17]));
  double scale=previewScale;
  double rr=targetRadius*scale;
  if(t<=0){
   double angle=0.;
   cursor=V(width*.5+rr*cos(angle),height*.54+rr*sin(angle));
   m.reset(cursor);
  }else if(dt>.12){
   double angle=targetSpeed/targetRadius*t;
   cursor=V(width*.5+rr*cos(angle),height*.54+rr*sin(angle));
   m.reset(cursor);
  }else{
   double sampleDt=max(.0001,dt);
   int steps=max(1,(int)ceil(sampleDt/.002));
   double sub=sampleDt/steps;
   double begin=max(0.,t-sampleDt);
   for(int i=1;i<=steps;i++){
    double tau=begin+sub*i;
    double angle=targetSpeed/targetRadius*tau;
    cursor=V(width*.5+rr*cos(angle),height*.54+rr*sin(angle));
    if(expose)d.exposure.sample(cursor);
    advance(false,sub);
   }
  }
 }else advance(press,stepDt);
 bool liquid=v[5]==2;
 if(expose&&!m.reversing)d.exposure.resolve(cursor,dt,m.turnRate,previewScale);
 else d.exposure.reset();
 bool smoothInverse=v[5]==1&&v[25];
 d.rawMask=liquid||smoothInverse;d.keyline=v[4]&&!d.rawMask;d.invert=v[5]!=0;d.bounce=v[6]?v[7]:0;
 d.render(m,frame,v[11]*previewScale,v[2],v[3]);
 if(mode==3){
  double rr=max(10.,double(v[17]))*previewScale;
  double cx=width*.5,cy=height*.54;
  int reach=(int)ceil(rr+2.);
  for(int y=max(0,(int)floor(cy)-reach);y<min(height,(int)ceil(cy)+reach);y++)
   for(int x=max(0,(int)floor(cx)-reach);x<min(width,(int)ceil(cx)+reach);x++){
    double dist=sqrt((x-cx)*(x-cx)+(y-cy)*(y-cy));
    if(abs(dist-rr)>1.15)continue;
    unsigned &pixel=pixels[y*width+x];
    const unsigned alpha=118,ink=0x77777a;
    for(int shift=0;shift<24;shift+=8)
     pixel=(pixel&~(255u<<shift))|(((((pixel>>shift)&255)*(255-alpha)+((ink>>shift)&255)*alpha+127)/255)<<shift);
   }
 }
 int ox=(int)round(cursor.x)-frame.hx,oy=(int)round(cursor.y)-frame.hy;
 if(mode==1&&t>=1.55){ox=(int)round(width*.5-min(width*.36,height*.25))-frame.hx;oy=(int)round(height*.54-min(width*.36,height*.25))-frame.hy;}
 if(ripple){
  static water::Field field;
  field.count=0;
  if(manual){
   for(int i=0;i<taps;i++){
    const int *hit=v+43+7*i;
    field.add(hit[0],hit[1],t-hit[2]*.001,water::sizeFor(hit[3])*previewScale,
              water::Parameters(hit[4],hit[5],hit[6]));
   }
  }else{
   field.add(int(round(a0.x)),int(round(a0.y)),t-first,scale,params);
   if(pair)field.add(int(round(a1.x)),int(round(a1.y)),t-second,scale,params);
  }
  if(field.count){
   static std::vector<unsigned> original;
   original.assign(pixels,pixels+width*height);
   field.draw(original.data(),width,width,height,0,0,pixels,width,false);
  }
 }
 // Sample the intact preview buffer before any part of the cursor is painted.
 if(liquid){
  GlassImage scene(pixels,width,height,ox,oy);
  glass.apply(d,frame,v[11]*previewScale,v[4],scene,v[22],v[23],scene);
 }
 if(smoothInverse)alphaInverse.apply(d,frame,v[4],GlassImage(pixels,width,height,ox,oy));
 for(int y=0;y<N;y++)for(int x=0;x<N;x++){
  int xx=ox+x,yy=oy+y,k=y*N+x;
  if(xx<0||xx>=width||yy<0||yy>=height)continue;
  unsigned &c=pixels[yy*width+xx],b=frame.b[k];
  if(v[5]==1&&!smoothInverse){
   if(frame.a[k/8]&(128>>(k&7)))c^=b;
   else c=b|0xff000000;
  }else if(b>>24){
   unsigned a=b>>24,j=0xff000000;
   for(int s=0;s<24;s+=8)j|=((((c>>s)&255)*(255-a)+((b>>s)&255)*a+127)/255)<<s;
   c=j;
  }
 }
 return (int)(m.speed*(animate?1.0/previewScale:dpi));
}











