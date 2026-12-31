#pragma once
// Included by shape.h after V and Mask. A shutter covers just the newest
// part of the measured path, never an average of cursor positions.
struct MotionBlur {
 enum { History=64, MaxLength=16, MaxTaps=4*MaxLength, One=4096 };
 V path[History];
 int count=0;
 struct Tap { int dx,dy,weight; } taps[MaxTaps];
 int used=0,left=0,right=0,top=0,bottom=0;
 struct Sum { unsigned alpha,light; } sums[N*N];
 bool active()const{return used!=0;}
 void reset(){count=used=0;}
 void sample(V p){
  if(count&&path[count-1].x==p.x&&path[count-1].y==p.y)return;
  if(count<History)path[count++]=p;
  else path[History-1]=p;
 }
 void tap(int dx,int dy,double weight){
  int w=int(weight*One+.5);
  if(!w||(!dx&&!dy))return;
  for(int i=used-1;i>=0;i--){
   if(taps[i].dx==dx&&taps[i].dy==dy){taps[i].weight+=w;return;}
  }
  if(used<MaxTaps)taps[used++]=Tap{dx,dy,w};
 }
 void resolve(V p,double dt,double turnRate,double scale=1.){
  used=0;
  sample(p);
  int n=count;
  count=1;
  V start=path[0];
  path[0]=p;
  if(n<2||dt<.001||dt>.040)return;
  V chord=start-p;
  double distance=chord.mag(),speed=distance/dt;
  if(distance<1.5||distance>640.||speed>16000.*scale)return;
  double strength=.40*smooth((speed/scale-600.)/800.);
  if(strength<.003)return;
  double reach=min(double(MaxLength),distance*.55);
  int steps=(int)ceil(reach);
  // Walk back from the live tip through the in-frame position samples.
  // With just two endpoints, approximate the arc through both using the
  // measured angular rate. A reversal must never extend across the corner.
  V pos=p,seg;
  double base=0.,span=0.;
  int j=n-1;
  for(int i=0;i<steps;i++){
   double u=(i+.5)/steps,travel=u*reach;
   V d;
   if(n==2){
    double fraction=travel/distance;
    double angle=max(-.8,min(.8,turnRate*dt));
    d=chord*fraction+V(-chord.y,chord.x)*(.5*angle*fraction*(1.-fraction));
   }else{
    while(travel>base+span&&j>0){
     pos=path[j];base+=span;--j;
     seg=(j?path[j]:start)-pos;span=seg.mag();
     if(seg.dot(chord)<0.)return;
    }
    if(span<.0001)break;
    d=pos-p+seg*((travel-base)/span);
   }
   // Merge bilinear offsets once per frame, not once per source pixel.
   int x=(int)floor(d.x),y=(int)floor(d.y);
   double fx=d.x-x,fy=d.y-y,w=strength*2.*(1.-u)/steps;
   tap(x,y,w*(1.-fx)*(1.-fy));tap(x+1,y,w*fx*(1.-fy));
   tap(x,y+1,w*(1.-fx)*fy);tap(x+1,y+1,w*fx*fy);
  }
 }
 // Reserve room for the trailing edge of a 168 px stroke on the 192 px
 // canvas. Changing the bitmap origin and its hotspot together preserves
 // the physical screen position of every point on the sharp foreground.
 void fit(Mask &out,const V *points,int size){
  int dx0=0,dx1=0,dy0=0,dy1=0;
  for(int i=0;i<used;i++){
   dx0=min(dx0,taps[i].dx);dx1=max(dx1,taps[i].dx);
   dy0=min(dy0,taps[i].dy);dy1=max(dy1,taps[i].dy);
  }
  double x0=0.,x1=0.,y0=0.,y1=0.;
  for(int i=0;i<size;i++){
   x0=min(x0,points[i].x);x1=max(x1,points[i].x);
   y0=min(y0,points[i].y);y1=max(y1,points[i].y);
  }
  left=int(floor(x0))-2+dx0;right=int(ceil(x1))+2+dx1;
  top=int(floor(y0))-2+dy0;bottom=int(ceil(y1))+2+dy1;
  if(right-left>=N||bottom-top>=N){used=0;return;}
  out.hx=max(-left,min(out.hx,N-1-right));
  out.hy=max(-top,min(out.hy,N-1-bottom));
  left+=out.hx;right+=out.hx;top+=out.hy;bottom+=out.hy;
  for(int y=top;y<=bottom;y++)memset(sums+y*N+left,0,(right-left+1)*sizeof(Sum));
 }
 // Called only for the solid silhouette and keyline, never the click ring.
 void spread(int k,unsigned a,unsigned c){
  for(int i=0;i<used;i++){
   const Tap &t=taps[i];
   Sum &s=sums[k+t.dy*N+t.dx];
   unsigned w=t.weight*a;
   s.alpha+=w;s.light+=w*c;
  }
 }
 void composite(Mask &out,const unsigned short *coverage){
  for(int y=top;y<=bottom;y++)for(int x=left;x<=right;x++){
   int k=y*N+x;
   const Sum &s=sums[k];
   if(!s.alpha||coverage[k])continue;
   unsigned src=out.b[k],a=src>>24;
   unsigned under=((s.alpha+One/2)/One*(255-a)+127)/255;
   if(!under)continue;
   unsigned total=a+under;
   unsigned c=((src&255)*a+under*(s.light/s.alpha)+total/2)/total;
   out.b[k]=(total<<24)|c*0x10101;
   if(total>=128)out.a[k/8]&=~(128>>(k&7));
  }
 }
};
