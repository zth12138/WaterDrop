#pragma once
#define UNICODE
#define _UNICODE
#define WINVER 0x0601
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <shellapi.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <algorithm>
using namespace std;
// Render directly at presentation size.
const int N=192,STR=N/8,BYTES=STR*N,SUB=8,DX=128;
const double PI=3.141592653589793;
struct V{
 double x,y;
 V(double a=0,double b=0):x(a),y(b){}
 V operator+(V b)const{return V(x+b.x,y+b.y);}
 V operator-(V b)const{return V(x-b.x,y-b.y);}
 V operator*(double k)const{return V(x*k,y*k);}
 double dot(V b)const{return x*b.x+y*b.y;}
 double mag()const{return sqrt(x*x+y*y);}
 V norm()const{double m=mag();return m>.000001?*this*(1./m):V(0,1);}
 V limit(double l)const{double m=mag();return m>l?*this*(l/m):*this;}
};
double clamp1(double x){return min(1.,max(0.,x));}
double smooth(double x){x=clamp1(x);return x*x*(3-2*x);}
enum VisualKind{VIS_NORMAL=0,VIS_BUSY=1,VIS_UNRESPONSIVE=2,VIS_RESIZE=3,VIS_PRECISION=4,VIS_LINK=5};
struct Mask{
 int hx,hy;
 BYTE a[BYTES];
 DWORD b[N*N];
 void clear(){memset(a,255,sizeof(a));memset(b,0,sizeof(b));}
 bool same(const Mask &m)const{return hx==m.hx&&hy==m.hy&&!memcmp(a,m.a,sizeof(a))&&!memcmp(b,m.b,sizeof(b));}
};
#include "motion_blur.h"
namespace StretchSettings {
 const int minStart=50,maxFull=10000,gap=200;
 const int minReturn=10,maxReturn=400;
 // Retain the original velocity clamp throughout the old slider range.
 inline double speedLimit(double high,double scale=1.){return max(6000.*scale,high*1.20);}
}
// A monotone curve with zero slope at both endpoints, including the biased presets.
double response(double t,int curve){
 t=clamp1(t);
 if(curve==0)t*=.42+.58*t;
 if(curve==2)t=1.-(1.-t)*(.42+.58*(1.-t));
 return smooth(t);
}
struct Motion {
 V prev,vel,turnDir,back,revDir,lastDir;
 double speed,age,amount,fastTime,quietTime,turnRate,turnQuiet,curl,curlRate,dirRate;
 bool held,started,streak,turnStarted,reversing;
 double squash=0,rate=0,pressAge=10;
 // Net travel from the last reliable sample, in the same backward direction
 // as 'back'. Small opposite samples cancel instead of adding up as turns.
 V stopTravel;
 bool stopping=false;
 // Only the silhouette is filtered. Input, hit testing and corner detection
 // use the current sample. Both sides of a role morph read the same pose.
 struct StretchPose {
  V axis;
  double amount=0.,curvature=0.,bend=0.,ball=0.;
 } pose;
 void smoothStretch(double previous,double dt,bool moving){
  // Integrate a linear ramp between the two stretch samples. A fixed blend
  // per frame would make the tail stiffer at higher display refresh rates.
  const double tau=.012;
  double follow=1.-exp(-dt/tau);
  if(reversing)pose.amount=amount*smooth((amount-.08)/.12);
  else pose.amount+=(previous-pose.amount)*follow+(amount-previous)*(1.-follow*tau/dt);
  if(amount==0.&&pose.amount<.002){pose=StretchPose();return;}
  if(pose.axis.mag()<.5||pose.amount<.025)pose.axis=back;
  else if(moving&&!reversing){
   // Follow the short arc. Carry the expected turn through a smooth circle
   // so filtering the residual does not pull the tail inside the tangent.
   V a=pose.axis;
   double delta=atan2(a.x*back.y-a.y*back.x,a.dot(back));
   double predicted=turnRate*dt;
   if(predicted*delta<=0.)predicted=0.;
   else if(abs(predicted)>abs(delta))predicted=delta;
   double step=delta-(delta-predicted)*exp(-dt/.010);
   pose.axis=(a*cos(step)+V(-a.y,a.x)*sin(step)).norm();
  }
  // Fade the existing bend on a missing sample or a stop. Never feed a
  // direction reversal into the arc, and keep the old axis until retracted.
  double k=speed>400.?max(-.055,min(.055,-.75*turnRate/max(450.,speed))):0.;
  double side=(!moving||reversing)?0.:max(-1.,min(1.,vel.dot(V(-back.y,back.x))/1100.));
  double blend=1.-exp(-dt/(reversing?.006:.011));
  pose.curvature+=(k-pose.curvature)*blend;
  pose.bend+=(side-pose.bend)*blend;
  pose.ball+=(clamp1(curl)-pose.ball)*blend;
 }
 void spring(bool down,double dt){
  if(down&&!held)pressAge=0;
  // Integrate in small steps, retaining velocity across rapid consecutive clicks.
  // Short taps get a minimum 52 ms compression. Release is underdamped.
  double left=dt;
  while(left>.000001){
   double h=min(left,.002); left-=h;
   bool push=pressAge<.052||down;
   double goal=push?(1.-smooth((pressAge-.065)/.085)):0.;
   double f=push?58.:38., damping=push?.79:.32;
   rate+=h*(f*f*(goal-squash)-2.*damping*f*rate);
   squash+=h*rate;
   pressAge+=h;
  }
  if((down&&pressAge>.24)||(!down&&pressAge>.25&&abs(squash)<.004&&abs(rate)<.15))squash=rate=0;
 }
 Motion():speed(0),age(2),amount(0),fastTime(0),quietTime(0),turnRate(0),turnQuiet(0),curl(0),curlRate(0),dirRate(0),held(false),started(false),streak(false),turnStarted(false),reversing(false){}
 void reset(V p){*this=Motion();prev=p;started=true;}
 void update(V p,bool down,double dt,bool doClick,int low=1100,int high=2400,int curve=1,bool springOn=true,bool stretchHeld=false,double cursorWidth=54.,int returnSpeed=100,double inputScale=1.){
  if(!started||dt>.12||(p-prev).mag()>640){
   // A gap while Windows starts a move must not synthesize a second press.
   bool stillHeld=started&&held&&down;
   reset(p);held=stillHeld;dt=.00556;
  }

  dt=max(.001,min(.060,dt));
  V d=prev-p;prev=p;
  V target=(d*(1./dt)).limit(StretchSettings::speedLimit(high,inputScale));
  double wanted=target.mag();
  double vthr=min(120.*inputScale,low*.25);
  bool fast=wanted>vthr;
  V rawDir=fast?target.norm():V();

  // A short final sample can have an arbitrary angle on an integer pixel
  // grid. Gate direction, not the pointer position or the speed of extension.
  bool resumed=false;
  const double stepLength=d.mag(),confirm=4.*inputScale;
  if(max(amount,pose.amount)<.02||back.mag()<.5){
   stopping=false;
   if(!fast&&!reversing&&speed<vthr){back=V();dirRate=0.;}
  }else{
   V reference=reversing?revDir:back;
   bool aligned=d.dot(reference)>=.94*stepLength;
   if(!stopping&&stepLength<confirm&&(!fast||wanted<speed*.55||!aligned)){
    stopping=true;stopTravel=V();
   }
   if(stopping){
    stopTravel=stopTravel+d;
    if(fast&&(stepLength>=confirm||stopTravel.mag()>=confirm)){
     // One decisive sample or sustained travel confirms the new heading.
     if(stepLength<confirm)rawDir=stopTravel.norm();
     target=rawDir*wanted;
     stopping=false;resumed=true;
     vel=target;turnStarted=false;dirRate=0.;
    }else{
     // Keep the last visible axis. Forward travel can still drive slow
     // stretching, but a stray sideways pixel must not drive the spring.
     if(!aligned)wanted=0.;
     fast=false;target=V();dirRate=0.;
    }
   }
  }
  vel=vel+(target-vel)*(1.-exp(-dt/.018));
  speed+=(wanted-speed)*(1.-exp(-dt/(wanted>speed?.017:.028)));
  double measured=speed;
  if(!streak){
   fastTime=measured>low?fastTime+min(.009,dt):0.;
   if(fastTime>=.014){streak=true;quietTime=0.;}
  }else{
   quietTime=measured<low*.88?quietTime+dt:0.;
   if(quietTime>.030){streak=false;fastTime=0.;}
  }
  // Compare this frame's turn with the recent angular-rate estimate. Smooth
  // circles follow the prediction, while a sharp corner produces an excess.
  double spin=0.,excess=0.;
  V prior=resumed?back:lastDir;
  if(fast&&prior.mag()>.5){
   double da=atan2(prior.x*rawDir.y-prior.y*rawDir.x,prior.dot(rawDir));
   // A heading acquired after a stop is a direction, not angular velocity.
   if(!resumed)spin=da/dt;
   excess=abs(da-dirRate*dt);
  }
  lastDir=fast?rawDir:V();
  if(back.mag()<.5&&fast)back=rawDir;
  if(fast&&!reversing&&(excess>.50||back.dot(rawDir)<-.25)){
   reversing=true;revDir=rawDir;
   amount=pose.amount; // Brake from the visible length, without filter lag.
   turnRate=0.;turnStarted=false;curl=0.;curlRate=0.;
  }
  if(fast){
   if(reversing)revDir=rawDir;
   else if(back.dot(rawDir)>=-.25)back=rawDir;
  }
  if(reversing)vel=target;
  dirRate+=(spin-dirRate)*(1.-exp(-dt/.07));
  if(reversing){turnRate=0.;turnDir=back;turnStarted=false;turnQuiet=0.;curl=0.;curlRate=0.;}
  else if(fast){
   V raw=vel.norm();
   if(!turnStarted){turnDir=raw;turnStarted=true;turnRate=0.;}
   else{
    double angle=atan2(turnDir.x*raw.y-turnDir.y*raw.x,turnDir.dot(raw));
    double observed=abs(angle)<.006?0.:angle/dt;
    double tau=turnRate*observed<0.?.010:.016;
    turnRate+=(observed-turnRate)*(1.-exp(-dt/tau));
    turnDir=raw;
   }
   turnQuiet=0.;
   if(amount<.01){turnRate=0.;turnDir=raw;turnStarted=true;}
  }else{turnRate=0.;turnQuiet=0.;turnStarted=false;}
  double estimatedCurve=speed>400.?1.9*turnRate/max(450.,speed):0.;
  double curlTarget=smooth((abs(estimatedCurve)*cursorWidth-1.0)/.75);
  double curlTime=dt;
  while(curlTime>.000001){
   double h=min(curlTime,.002);curlTime-=h;
   const double f=48.,damping=.46;
   curlRate+=h*(f*f*(curlTarget-curl)-2.*damping*f*curlRate);
   curl+=h*curlRate;
   if(curl<0.){curl=0.;if(curlRate<0.)curlRate=0.;}
   if(curl>1.2){curl=1.2;if(curlRate>0.)curlRate=0.;}
  }
  double aim=streak?response((measured-low)/max(1.,double(high-low)),curve):0.;
  if(down&&!stretchHeld){
   if(!held)amount=min(amount,pose.amount);
   aim=0;streak=false;fastTime=quietTime=0.;
  }
  if(stopping)aim=min(aim,amount);
  if(reversing)aim=0.;
  double previous=amount;
  double tau=aim>amount?.023:.039;
  double lim=dt*15.;
  if(reversing){tau=.014;lim=dt*24.;}
  else if(aim<amount){
   // Scale both the initial rate limit and the exponential settling tail.
   const double scale=max(StretchSettings::minReturn,min(StretchSettings::maxReturn,returnSpeed))*.01;
   tau/=scale;lim*=scale;
  }
  double step=(aim-amount)*(1.-exp(-dt/tau));
  amount+=max(-lim,min(lim,step));
  if(amount<.008&&aim<.008)amount=0;
  if(amount>.998&&aim>.998)amount=1;
  smoothStretch(previous,dt,fast);
  if(reversing&&amount<.08){
   amount=0.;pose=StretchPose();
   reversing=false;
   if(revDir.mag()>.5)back=revDir;
   turnDir=back;turnRate=0.;turnStarted=true;turnQuiet=0.;
  }
  age+=dt;
  if(down&&!held)age=0;
  if(springOn)spring(down,down&&!held?min(dt,.008):dt);else {squash=rate=0;pressAge=10;}
  if(!doClick&&!springOn&&age>.12)age=2;
  held=down;
 }
 bool stretching()const{return amount>0.||pose.amount>0.||curl>.01||abs(curlRate)>.1;}
 bool active()const{return speed>2.||stretching()||age<.26||(!held&&(abs(squash)>.004||abs(rate)>.15));}
};
struct Draw{
 bool keyline=false,invert=true,rawMask=false;
 MotionBlur exposure;
 // Preserve the half-coverage contour. Tighten only the subpixel fringe.
 static float edgeCoverage(float a){
  float u=min(1.f,max(0.f,(a-.035f)/.93f));
  return u*(.44f+.56f*u*(3.f-2.f*u));
 }
 static unsigned inverseLevel(float a){
  // XOR masks are bit patterns, not alpha. Keep the ambiguous middle
  // values away from 0x7f/0x80 while retaining subpixel edge samples.
  float t=edgeCoverage(a);
  return (unsigned)(255.f*(t<.5f?.74f*t:1.f-.74f*(1.f-t))+.5f);
 }
 int bounce=65;
 // Non-inverting cursor uses an alpha blended charcoal fill and a pale outer edge.
 void solid(Mask &out,bool ring){
  int x0=1,y0=1,x1=N-2,y1=N-2;
  if(exposure.active()&&!ring){
   x0=max(x0,exposure.left);y0=max(y0,exposure.top);
   x1=min(x1,exposure.right);y1=min(y1,exposure.bottom);
  }
  for(int y=y0;y<=y1;y++)for(int x=x0;x<=x1;x++){
   int k=y*N+x;
   unsigned v=out.b[k]&255;
   if(!coverage[k]&&v){out.b[k]=(v<<24)|0xfafafa;continue;}
   unsigned edge=max(max(coverage[k-1],coverage[k+1]),max(coverage[k-N],coverage[k+N]));
   if(keyline){
    edge=max<unsigned>(edge,max(max(coverage[k-N-1],coverage[k-N+1]),max(coverage[k+N-1],coverage[k+N+1])));
    if(x>1&&x<N-2&&y>1&&y<N-2)
     edge=max<unsigned>(edge,max(max(coverage[k-2],coverage[k+2]),max(coverage[k-2*N],coverage[k+2*N])));
   }
   unsigned a=max(v,min(255u,(edge*255+512)/1024));
   if(a){
    unsigned c=(22*v+252*(a-v)+a/2)/a;
    out.b[k]=(a<<24)|c*0x10101;
    if(a>=128)out.a[k/8]&=~(128>>(k&7));
    if(exposure.active())exposure.spread(k,a,c);
   }
  }
  if(exposure.active())exposure.composite(out,coverage);
 }
 enum{P=120,ROWS=N*SUB};
 V vertex[P],unit[P],linkBase[P],linkUnit[P],textBase[P],textUnit[P],points[P];
 int count;
 double areaFactor,linkAreaFactor,textAreaFactor;
 int xs[ROWS][8],hits[ROWS];
 unsigned short coverage[N*N];
 void point(V p){
  vertex[count]=(p+V(1.1,1.1))*(1./24.65);
  unit[count]=(vertex[count]-V(.399,.399)).norm();
  ++count;
 }
 void bez(V a,V b,V c,V d){
  for(int i=0;i<20;i++){
   double t=i/20.,s=1.-t;
   point(a*(s*s*s)+b*(3*t*s*s)+c*(3*t*t*s)+d*(t*t*t));
  }
 }
 Draw(){
  count=0;
  V a(-.7,4),b(4,-.7),c(19.15,5.25),d(19.,14.35),e(14.35,19.),g(5.25,19.15);
  bez(a,V(-2.03,-.41),V(-.41,-2.03),b);
  bez(b,V(8.65,.72),V(14.7,3.42),c);
  bez(c,V(25.65,7.73),V(24.95,13.2),d);
  bez(d,V(15.55,15.04),V(15.04,15.55),e);
  bez(e,V(13.2,24.95),V(7.73,25.65),g);
  bez(g,V(3.42,14.7),V(.72,8.65),a);
  areaFactor=area(vertex);

  // Hand silhouette (72 smooth contour points, clockwise from the palm root).
  // Fingers: tall index, three softer folded knuckles, diagonal thumb, rounded heel.
  V finger[]={
   V(0.2074,0.9843),V(0.1476,0.9836),V(0.0894,0.9709),V(0.0353,0.9465),V(-0.0123,0.9111),V(-0.0545,0.8690),
   V(-0.0936,0.8241),V(-0.1291,0.7764),V(-0.1624,0.7270),V(-0.1984,0.6795),V(-0.2393,0.6363),V(-0.2742,0.5886),
   V(-0.2549,0.5363),V(-0.1976,0.5302),V(-0.1461,0.5594),V(-0.0985,0.5951),V(-0.0542,0.6350),V(-0.0458,0.5811),
   V(-0.0458,0.5213),V(-0.0458,0.4615),V(-0.0458,0.4017),V(-0.0458,0.3420),V(-0.0458,0.2822),V(-0.0458,0.2224),
   V(-0.0458,0.1626),V(-0.0458,0.1028),V(-0.0456,0.0430),V(-0.0095,0.0006),V(0.0405,0.0251),V(0.0458,0.0837),
   V(0.0458,0.1435),V(0.0458,0.2033),V(0.0458,0.2631),V(0.0458,0.3229),V(0.0458,0.3827),V(0.0470,0.4423),
   V(0.0917,0.4290),V(0.0916,0.3692),V(0.0916,0.3095),V(0.0918,0.2497),V(0.1275,0.2069),V(0.1777,0.2309),
   V(0.1833,0.2895),V(0.1833,0.3493),V(0.1833,0.4091),V(0.2094,0.4466),V(0.2291,0.4026),V(0.2291,0.3429),
   V(0.2291,0.2831),V(0.2554,0.2335),V(0.3092,0.2452),V(0.3208,0.3019),V(0.3208,0.3617),V(0.3208,0.4215),
   V(0.3593,0.4462),V(0.3666,0.3902),V(0.3666,0.3304),V(0.3916,0.2803),V(0.4458,0.2898),V(0.4582,0.3462),
   V(0.4582,0.4060),V(0.4582,0.4658),V(0.4582,0.5256),V(0.4582,0.5854),V(0.4582,0.6452),V(0.4582,0.7050),
   V(0.4565,0.7647),V(0.4390,0.8214),V(0.4101,0.8732),V(0.3694,0.9165),V(0.3206,0.9503),V(0.2659,0.9731)
  };

  path(finger,sizeof(finger)/sizeof(finger[0]),V(1,0),1.,1);
  double minAlong=1.e9,tipAcross=0.;int tipCount=0;
  for(int i=0;i<P;i++)minAlong=min(minAlong,points[i].y);
  for(int i=0;i<P;i++)if(points[i].y<=minAlong+.012){tipAcross+=points[i].x;tipCount++;}
  V tip(tipCount?tipAcross/tipCount:0.,minAlong);
  for(int i=0;i<P;i++){
   linkBase[i]=points[i]-tip;
   linkUnit[i]=(linkBase[i]-V(.10,.73)).norm();
  }
  linkAreaFactor=area(linkBase);

  // The I-beam is centered on the insertion point. A radial projection of
  // its concave caps doubles back, so map perimeter distance to the ring.
  const V ibeam[]={V(-.18,-.415),V(.18,-.415),V(.22,-.375),V(.22,-.355),
   V(.038,-.355),V(.038,.355),V(.22,.355),V(.22,.375),
   V(.18,.415),V(-.18,.415),V(-.22,.375),V(-.22,.355),
   V(-.038,.355),V(-.038,-.355),V(-.22,-.355),V(-.22,-.375)};
  path(ibeam,sizeof(ibeam)/sizeof(ibeam[0]),V(1,0),1.);
  double distance[P+1]={};
  for(int i=0;i<P;i++){
   textBase[i]=points[i];
   distance[i+1]=distance[i]+(points[(i+1)%P]-points[i]).mag();
  }
  // Start at the middle of the horizontal top edge, pointing straight up.
  for(int i=0;i<P;i++){
   double angle=2.*PI*(distance[i]+textBase[0].x)/distance[P];
   textUnit[i]=V(sin(angle),-cos(angle));
  }
  textAreaFactor=area(textBase);
 }
 double area(const V* poly) const {
  double twice=0;
  for(int i=0;i<P;i++){
   V a=poly[i],b=poly[(i+1)%P];
   twice+=a.x*b.y-a.y*b.x;
  }
  return .5*abs(twice);
 }
 // Continuous polygon, with eight scanline samples and 1/128-pixel horizontal integration.
 void raster(Mask &out){
  memset(coverage,0,sizeof(coverage));memset(hits,0,sizeof(hits));
  int y0=ROWS,y1=0;
  for(int i=0;i<P;i++){
   V a=points[i],b=points[(i+1)%P];
   if(b.y<a.y)swap(a,b);
   int lo=max(0,(int)ceil((a.y+out.hy+.5)*SUB-.5)),hi=min<int>(ROWS,(int)ceil((b.y+out.hy+.5)*SUB-.5));
   if(lo>=hi)continue;
   y0=min(y0,lo);y1=max(y1,hi);
   double dx=(b.x-a.x)/(b.y-a.y)/SUB*DX;
   double x=(a.x+out.hx+.5)*DX+(lo+.5-(a.y+out.hy+.5)*SUB)*dx;
   for(int j=lo;j<hi;j++,x+=dx)if(hits[j]<8)xs[j][hits[j]++]=(int)(x+.5);
  }
  for(int row=y0;row<y1;row++){
   int k=hits[row],*array=xs[row];if(k<2)continue;
   if(k==2){if(array[0]>array[1])swap(array[0],array[1]);}else sort(array,array+k);
   unsigned short *rowData=coverage+(row/SUB)*N;
   for(int j=0;j+1<k;j+=2){
    int l=max(0,array[j]),r=min(N*DX,array[j+1]);
    while(l<r){int right=min(r,((l/DX)+1)*DX);rowData[l/DX]+=(right-l);l=right;}
   }
  }
  for(int y=y0/SUB;y<(y1+SUB-1)/SUB;y++)for(int x=0;x<N;x++){
   int k=y*N+x;unsigned v=coverage[k];if(!v)continue;
   // Both desktop-sampled materials need the original unmodified coverage.
   const unsigned full=SUB*DX;
   bool inverse=invert&&!rawMask;
   unsigned level=inverse&&v<full?inverseLevel(v/float(full)):(min(full,v)*255+full/2)/full;
   out.b[k]=level*0x010101;
   // An inset keyline keeps the inverse readable on mid-gray. Account for
   // diagonal spacing and keep the outer antialias samples and hotspot intact.
   const float keyStart=.57f;
   if(inverse && keyline && v>=full*keyStart && x>0 && x<N-1 && y>0 && y<N-1 && (abs(x-out.hx)>1||abs(y-out.hy)>1)){
    unsigned neighbor=min(min(coverage[k-1],coverage[k+1]),min(coverage[k-N],coverage[k+N]));
    unsigned diag=min(min(coverage[k-N-1],coverage[k-N+1]),min(coverage[k+N-1],coverage[k+N+1]));
    float inset=min(neighbor/float(full),diag/float(full)+.414214f);
    if(inset<keyStart){
     unsigned gray=30u+(unsigned)(35.f*(1.f-edgeCoverage(v/float(full)))+16.f*edgeCoverage((inset-.39f)/.18f));
     out.a[k/8]&=~(128>>(k&7));
     out.b[k]=gray*0x010101;
    }
   }
  }
 }
 void path(const V *src,int n,V axis,double width,int rounds=2){
  // A 34-point link-hand outline grows to 136 points after two rounds.
  // Keep the subdivision buffers large enough and stop before any overflow.
  V a[256],b[256];int count=min(256,max(0,n));
  for(int i=0;i<count;i++)a[i]=src[i];
  // Corner cutting rounds bridge/I-beam caps while the pen tip uses one pass.
  for(int pass=0;pass<rounds&&count*2<=256;pass++){
   for(int i=0;i<count;i++){
    V p=a[i],q=a[(i+1)%count];b[2*i]=p*.75+q*.25;b[2*i+1]=p*.25+q*.75;
   }
   count*=2;for(int i=0;i<count;i++)a[i]=b[i];
  }
  V normal(-axis.y,axis.x);
  for(int i=0;i<P;i++){
   double f=double(i)*count/P;int j=(int)f;double u=f-j;
   V p=a[j%count]*(1.-u)+a[(j+1)%count]*u;
   points[i]=axis*(p.x*width)+normal*(p.y*width);
  }
 }
 void finish(const Motion &m,Mask &out,double width,bool click,int visual,double morph,bool ripple){
  if(!invert&&exposure.active())exposure.fit(out,points,P);
  double t=m.age;raster(out);
  bool ring=ripple&&click&&visual!=VIS_UNRESPONSIVE&&t<.24&&morph<.35;
  if(ring){
   double u=t/.24,rad=width*(.28+.78*(1.-(1.-u)*(1.-u)));
   double halfStroke=.46+.62*(1.-u);
   int reach=(int)ceil(rad+halfStroke+1);
   for(int y=-reach;y<=reach;y++)for(int x=-reach;x<=reach;x++){
    int xx=x+out.hx,yy=y+out.hy;
    if(xx<2||yy<2||xx>=N-2||yy>=N-2)continue;
    int k=yy*N+xx;
    if(coverage[k]||coverage[k-1]||coverage[k+1]||coverage[k-N]||coverage[k+N])continue;
    double d=abs(sqrt((double)x*x+(double)y*y)-rad);
    if(d>halfStroke+.5)continue;
    unsigned alpha=(unsigned)(202*clamp1(halfStroke+.5-d)*(1.-smooth((u-.47)/.53))*(1.-smooth(morph/.35)));
    out.b[k]=alpha*0x010101;
   }
  }
  if(!invert)solid(out,ring);
 }
 void renderSpecial(const Motion &m,Mask &out,double w,int visual,int role,double phase,bool down,bool layoutOnly=false){
  V axis(1,0);V outline[24];int n=0;
  if(visual==VIS_RESIZE){
   if(role==2)axis=V(.70710678,.70710678);
   else if(role==3)axis=V(.70710678,-.70710678);
   else if(role==5)axis=V(0,1);
   double along=role==6?m.speed:abs(m.vel.dot(axis));
   double drag=clamp1(along/2400.);
   if(role==6){
    V all[]={V(0,-.37),V(.13,-.19),V(.055,-.19),V(.055,-.055),V(.19,-.055),V(.19,-.13),V(.37,0),V(.19,.13),V(.19,.055),V(.055,.055),V(.055,.19),V(.13,.19),V(0,.37),V(-.13,.19),V(-.055,.19),V(-.055,.055),V(-.19,.055),V(-.19,.13),V(-.37,0),V(-.19,-.13),V(-.19,-.055),V(-.055,-.055),V(-.055,-.19),V(-.13,-.19)};
    n=24;for(int i=0;i<n;i++)outline[i]=all[i];
   }else{
    bool positive=m.vel.dot(axis)<0.;
    double plusTip=.37+(positive?.15:.072)*drag,minusTip=.37+(positive?.072:.15)*drag;
    double plusShoulder=.20+(positive?.11:.05)*drag,minusShoulder=.20+(positive?.05:.11)*drag;
    V bridge[]={V(plusTip,0),V(plusShoulder,.15),V(plusShoulder,.045),V(-minusShoulder,.045),V(-minusShoulder,.15),V(-minusTip,0),V(-minusShoulder,-.15),V(-minusShoulder,-.045),V(plusShoulder,-.045),V(plusShoulder,-.15)};
    n=10;for(int i=0;i<n;i++)outline[i]=bridge[i];
   }
   double sizeScale=(role==2||role==3)?1.62:1.35;
   path(outline,n,axis,w*sizeScale);
   double wake=.07*exp(-max(0.,phase)/.075)*sin(max(0.,phase)*22.);
   double press=clamp1(abs(m.squash));
   double axial=1.+(role==6?.10*drag:0.)+wake-(down?.06*press:.02*press);
   double cross=(role==6?1.+.10*drag:1.-.40*.30*drag)+(down?.03*press:0.);
   V normal(-axis.y,axis.x);
   for(int i=0;i<P;i++){V p=points[i];points[i]=axis*(p.dot(axis)*axial)+normal*(p.dot(normal)*cross);}
  }else if(role==9){
   V cross[]={V(-.035,-.34),V(.035,-.34),V(.035,-.035),V(.34,-.035),V(.34,.035),V(.035,.035),V(.035,.34),V(-.035,.34),V(-.035,.035),V(-.34,.035),V(-.34,-.035),V(-.035,-.035)};
   n=12;for(int i=0;i<n;i++)outline[i]=cross[i];path(outline,n,axis,w);
   double s=1.-.045*clamp1(abs(m.squash));for(int i=0;i<P;i++)points[i]=points[i]*s;
  }else if(role==10){
   // Draw in nib coordinates. A single, narrow waist separates the rounded
   // end cap from the shaft, so the silhouette works with all materials.
   const V pen[]={
    V(0,0),V(.064,-.029),V(.082,-.029),V(.234,-.090),V(.265,-.094),
    V(.879,-.094),V(.893,-.038),V(.946,-.038),V(.956,-.094),V(1.059,-.094),
    V(1.104,-.056),V(1.104,.056),V(1.059,.094),V(.956,.094),V(.946,.038),
    V(.893,.038),V(.879,.094),V(.265,.094),V(.234,.090),V(.082,.029),
    V(.064,.029)
   };
   const V shaft=V(.68,-.80).norm();
   path(pen,sizeof(pen)/sizeof(pen[0]),shaft,w,1);
   double tip=points[0].dot(shaft);
   for(int i=1;i<P;i++)tip=min(tip,points[i].dot(shaft));
   // Center the writing point on the shaft, slightly inside the nib.
   const V origin=shaft*(tip+.65);
   double press=1.-.045*clamp1(abs(m.squash));
   for(int i=0;i<P;i++)points[i]=(points[i]-origin)*press;
  }
  double minx=0,miny=0,maxx=0,maxy=0;
  for(int i=0;i<P;i++){minx=min(minx,points[i].x);miny=min(miny,points[i].y);maxx=max(maxx,points[i].x);maxy=max(maxy,points[i].y);}
  out.hx=max((int)ceil(2.-minx),min(N/2,(int)floor(N-3.-maxx)));
  out.hy=max((int)ceil(2.-miny),min(N/2,(int)floor(N-3.-maxy)));
  if(!layoutOnly)finish(m,out,w,false,visual,1.,false);
 }
 void render(const Motion &m,Mask &out,double width,bool stretch,bool click,int visual=VIS_NORMAL,int role=0,double phase=0.,bool down=false,bool layoutOnly=false){
  out.clear();
  const double w=width;
  const bool text=visual==VIS_PRECISION&&role==1;
  if(visual==VIS_RESIZE||(visual==VIS_PRECISION&&!text)){renderSpecial(m,out,w,visual,role,phase,down,layoutOnly);return;}
  double q=stretch?m.pose.amount:0.;
  if(visual==VIS_BUSY||visual==VIS_UNRESPONSIVE)q=0.;
  double morph=smooth(q*1.38);
  V dir=q>0.&&m.pose.axis.mag()>.5?m.pose.axis:m.back;
  V axis=dir.mag()>.5?dir.norm():(m.turnDir.mag()>.5?m.turnDir.norm():V(1,0)),normal(-axis.y,axis.x);
  if(visual==VIS_BUSY&&m.back.mag()<.5){axis=V(.70710678,.70710678);normal=V(-axis.y,axis.x);}
  double length=w+(min(168.,w*3.13)-w)*q;
  double r=w*(.40-.306*pow(q,.68));
  double half=max(0.,length*.5-r);
  V center=axis*(half*.98);
  double minx=0,miny=0,maxx=0,maxy=0;
  double bend=m.pose.bend*q*min(2.,w*.035);
  double curvature=m.pose.curvature;
  double curlBlend=visual==VIS_UNRESPONSIVE?1.:m.pose.ball*smooth((q-.02)/.09);
  // Keep the full centerline on one circular arc. The angular cap lets the
  // tail curl almost around the tip on a tight turn without folding into an
  // unstable multi-loop shape when the measured turn rate spikes.
  double maxCurlAngle=1.8;
  if(length>1.)curvature=max(-maxCurlAngle/length,min(maxCurlAngle/length,curvature));
  // Keep the entry bounce and press symmetric about the text hotspot.
  // Drag stretching is already controlled by Motion, just as for links.
  double textX=1.,textY=1.;
  if(text){
   double press=clamp1(abs(m.squash));
   double kick=.06*exp(-max(0.,phase)/.09)*sin(max(0.,phase)*19.);
   textX+=.05*press;
   textY+=kick-(down?.05*press:0.);
  }
  for(int i=0;i<P;i++){
   V rest,uv;
   if(text){
    rest=V(textBase[i].x*textX,textBase[i].y*textY)*w;
    uv=textUnit[i];
   }else if(visual==VIS_LINK){rest=linkBase[i]*w;uv=linkUnit[i];}
   else{rest=(vertex[i]-V(.048,.048))*w;uv=unit[i];}
   double a=uv.dot(axis),b=uv.dot(normal);
   double u=a*(1.+.467*(1.-a*a));
   double axial=half*u+r*a;
   double along=max(0.,min(length,axial+length*.5));
   double theta=curvature*along;
   double sn,cs;
   if(abs(curvature)<1.e-5){
    sn=along*(1.-theta*theta/6.);
    cs=along*(theta*.5-theta*theta*theta/24.);
   }else{
    sn=sin(theta)/curvature;
    cs=(1.-cos(theta))/curvature;
   }
   V crosswise=normal*cos(theta)-axis*sin(theta);
   V centerline=axis*(sn-length*.5)+normal*cs;
   double side=b*r*(1.-.12*a*q);
   double softBend=bend*(1.-u*u);
   V streak=center+centerline+crosswise*side+normal*softBend;
   V p=rest*(1.-morph)+streak*morph;
   V ball=uv*(w*.50);
   p=p*(1.-curlBlend)+ball*curlBlend;
   points[i]=p;
  }
  // A stretched I-beam needs more ink than the thin idle stem. Approach
  // the link's cross section as the caps fold into the moving silhouette.
  double baseArea=visual==VIS_LINK?linkAreaFactor:areaFactor;
  if(text){
   double idle=textAreaFactor*textX*textY;
   baseArea=linkAreaFactor+(idle-linkAreaFactor)*(1.-morph)*(1.-morph);
  }
  double gain=q>0?baseArea*w*w/max(1.,area(points)):1.;
  gain=gain*(1.-curlBlend)+curlBlend;
  for(int i=0;i<P;i++){
   V p=points[i];
   if(q>0)p=p+normal*((gain-1.)*p.dot(normal));
   points[i]=p;
   minx=min(minx,p.x);miny=min(miny,p.y);maxx=max(maxx,p.x);maxy=max(maxy,p.y);
  }
  if(visual==VIS_BUSY||visual==VIS_UNRESPONSIVE){
   double pulse=visual==VIS_BUSY?.06*sin(2.*PI*phase/.88+.14*sin(2.*PI*phase/.88)):0.;
   if(visual==VIS_BUSY)pulse*=1.-.72*clamp1(abs(m.squash));
   double scale=1.;
   if(visual==VIS_UNRESPONSIVE){double cycle=fmod(max(0.,phase),1.65)/1.65;scale=cycle<.35?1.12-.12*smooth(cycle/.35):1.+.12*smooth((cycle-.35)/.65);}
   double major=visual==VIS_BUSY?1.+pulse:scale,minor=visual==VIS_BUSY?1.-pulse:scale;
   for(int i=0;i<P;i++){V p=points[i];points[i]=axis*(p.dot(axis)*major)+normal*(p.dot(normal)*minor);}
   minx=miny=maxx=maxy=0.;for(int i=0;i<P;i++){V p=points[i];minx=min(minx,p.x);miny=min(miny,p.y);maxx=max(maxx,p.x);maxy=max(maxy,p.y);}
  }
  // Prevent movement along a diagonal from shrinking both dimensions in transition.
  double major=max(maxx-minx,maxy-miny);
  // Ease out the size correction as the tail reaches rest or becomes a ball.
  double correction=smooth(q/.09)*(1.-smooth((curlBlend-.68)/.17));
  if(text)correction*=morph;
  if(correction>0.&&major<.995*w){
   // Align the correction to the travel direction to avoid snapping near the diagonal.
   double outSpan=major,goal=major+correction*(.995*w-major);
   for(int pass=0;pass<5 && outSpan<goal;pass++){
    double mul=min(1.09,max(1.,goal/outSpan));
    minx=miny=maxx=maxy=0.;
    for(int i=0;i<P;i++){
     V p=points[i];
     p=axis*(p.dot(axis)*mul)+normal*(p.dot(normal)/mul);
     points[i]=p;
     minx=min(minx,p.x);miny=min(miny,p.y);maxx=max(maxx,p.x);maxy=max(maxy,p.y);
    }
    outSpan=max(maxx-minx,maxy-miny);
   }
  }
  // Squash along the diagonal about the click point and compensate across it.
  // The determinant is 1, keeping area steady even during the overshoot.
  double clickGain=text?0.:(visual==VIS_BUSY?.22:(visual==VIS_UNRESPONSIVE?.12:1.));
  double scale=1.-.00265*bounce*clickGain*max(-.6,min(1.05,m.squash))*(1.-smooth(q/.38));
  if(scale!=1.){
   minx=miny=maxx=maxy=0;
   for(int i=0;i<P;i++){
    V p=points[i];
    double u=.5*(p.x+p.y)*scale,v=.5*(p.x-p.y)/scale;
    p=V(u+v,u-v);points[i]=p;
    minx=min(minx,p.x);miny=min(miny,p.y);maxx=max(maxx,p.x);maxy=max(maxy,p.y);
   }
  }
  // Keep the true input coordinate inside the head. No mouse movement is injected.
  // Stable hot spot, except when the extended shape needs extra room on one side.
  const int anchor=N/2;
  out.hx=max((int)ceil(2.-minx),min(anchor,(int)floor(N-3.-maxx)));
  out.hy=max((int)ceil(2.-miny),min(anchor,(int)floor(N-3.-maxy)));
  if(!layoutOnly)finish(m,out,width,click,visual,morph,!text);
 }
 void renderMorph(const Motion &m,Mask &out,double width,bool stretch,bool click,
                  int fromVisual,int fromRole,double fromPhase,
                  int toVisual,int toRole,double toPhase,bool down,double progress,
                  const V *sourceSnapshot=NULL){
  V from[P],to[P],raw[P];Mask layout;
  auto resample=[](const V *in,V *dst){
   double cumulative[P+1]={};
   for(int i=0;i<P;i++)cumulative[i+1]=cumulative[i]+(in[(i+1)%P]-in[i]).mag();
   double perimeter=cumulative[P];int seg=0;
   for(int i=0;i<P;i++){
    double d=perimeter*i/P;
    while(seg<P-1&&cumulative[seg+1]<d)seg++;
    double span=cumulative[seg+1]-cumulative[seg];
    double u=span>.000001?(d-cumulative[seg])/span:0.;
    dst[i]=in[seg]*(1.-u)+in[(seg+1)%P]*u;
   }
  };
  if(sourceSnapshot)for(int i=0;i<P;i++)from[i]=sourceSnapshot[i];
  else{
   render(m,layout,width,stretch,click,fromVisual,fromRole,fromPhase,down,true);
   for(int i=0;i<P;i++)raw[i]=points[i];resample(raw,from);
  }
  render(m,layout,width,stretch,click,toVisual,toRole,toPhase,down,true);
  for(int i=0;i<P;i++)raw[i]=points[i];resample(raw,to);
  auto signedArea=[](const V *p){double a=0.;for(int i=0;i<P;i++){V q=p[i],r=p[(i+1)%P];a+=q.x*r.y-q.y*r.x;}return a;};
  if(signedArea(from)*signedArea(to)<0.)for(int i=0;i<P/2;i++)swap(to[i],to[P-1-i]);
  int bestShift=0;double best=1.e300;
  for(int shift=0;shift<P;shift++){
   double cost=0.;
   for(int i=0;i<P;i++){V d=from[i]-to[(i+shift)%P];cost+=d.dot(d);}
   if(cost<best){best=cost;bestShift=shift;}
  }
  double e=clamp1(progress),minx=0.,miny=0.,maxx=0.,maxy=0.;
  for(int i=0;i<P;i++){
   points[i]=from[i]*(1.-e)+to[(i+bestShift)%P]*e;
   V p=points[i];minx=min(minx,p.x);miny=min(miny,p.y);maxx=max(maxx,p.x);maxy=max(maxy,p.y);
  }
  double fit=min(1.,min((N-5.)/max(1.,maxx-minx),(N-5.)/max(1.,maxy-miny)));
  if(fit<1.){
   minx=miny=maxx=maxy=0.;
   for(int i=0;i<P;i++){points[i]=points[i]*fit;V p=points[i];minx=min(minx,p.x);miny=min(miny,p.y);maxx=max(maxx,p.x);maxy=max(maxy,p.y);}
  }
  out.clear();
  int hx=(int)floor((N-1.-minx-maxx)*.5+.5),hy=(int)floor((N-1.-miny-maxy)*.5+.5);
  out.hx=max(2,min(N-3,hx));out.hy=max(2,min(N-3,hy));
  // Interpolate geometry first, then rasterize a single final mask.
  finish(m,out,width,false,toVisual,e,false);
 }
};




















