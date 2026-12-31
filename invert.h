#pragma once
#include "liquid.h"

// During a system window move, reproject only samples on the dragged window.
// Resize operations and pixels on the stationary desktop keep screen coordinates.
struct DragOffset {
 RECT local={};
 int dx=0,dy=0;
 void track(const RECT &before,const RECT &after,int originX,int originY){
  if(before.right-before.left!=after.right-after.left||
     before.bottom-before.top!=after.bottom-after.top)return;
  dx=after.left-before.left;dy=after.top-before.top;
  local=after;OffsetRect(&local,-originX,-originY);
 }
};

// Keep every pixel in one straight-alpha image. Only the color depends on
// the captured desktop. Windows blends coverage with the actual background.
struct AlphaInverse : EdgeField {
 struct Sample {int k; BYTE alpha,ink;};
 Sample samples[N*N];
 Mask geometry;
 int count=0;
 bool valid=false;
 void prepare(const Draw &draw,const Mask &frame){
  if(valid&&frame.same(geometry))return;
  valid=true;geometry=frame;count=0;
  seedRim(draw,frame,0,0,N-1,N-1);
  for(int k=0;k<N*N;k++){
   unsigned coverage=draw.coverage[k];
   if(!coverage&&frame.b[k]){
    // The click ripple is independent of the body and changes at rest.
    samples[count++]=Sample{k,BYTE(frame.b[k]&255),0};
    continue;
   }
   if(distance[k]>4.f){
    if(coverage)samples[count++]=Sample{k,255,0};
    continue;
   }
   float d=sqrtf(distance[k]);
   bool inside=d<.09f?insideAt(draw,k%N-frame.hx,k/N-frame.hy):coverage>=SUB*DX/2;
   if(!inside)d=-d;
   float cover=edgeIntegral(d);
   int alpha=int(255.f*cover+.5f);
   if(!alpha)continue;
   // Express the keyline as a share of the covered area. Never bake the
   // uncovered desktop into RGB, or coverage would be applied twice.
   float line=sat((cover-edgeIntegral(d-.70f))/cover);
   samples[count++]=Sample{k,BYTE(alpha),BYTE(255.f*line+.5f)};
  }
 }
 void apply(const Draw &draw,Mask &frame,bool outline,const GlassImage &image,const DragOffset *drag=NULL){
  prepare(draw,frame);
  frame.clear(); // keep hx/hy, remove the entire uncolored geometry mask
  bool live=image.pixels&&image.w>0&&image.h>0;
  for(int i=0;i<count;i++){
   const Sample &s=samples[i];
   int k=s.k,u=k%N,v=k/N,x=image.ox+u,y=image.oy+v;
   if(drag&&u>=drag->local.left&&u<drag->local.right&&v>=drag->local.top&&v<drag->local.bottom){
    x-=drag->dx;y-=drag->dy;
   }
   // A missing tile must not change the cursor format or introduce holes.
   DWORD rgb=0x1c1c1c;
   if(live){
    x=max(0,min(image.w-1,x));y=max(0,min(image.h-1,y));
    const BYTE *p=image.pixels+4*(y*image.w+x);
    rgb=0x00ffffffu-(DWORD(p[0])|(DWORD(p[1])<<8)|(DWORD(p[2])<<16));
   }
   unsigned ink=live?(outline?(s.ink*4u+2u)/5u:0u):s.ink;
   if(ink){
    unsigned gray=live?32u:248u;
    DWORD mixed=0;
    for(int shift=0;shift<24;shift+=8){
     unsigned value=(rgb>>shift)&255;
     mixed|=((value*(255-ink)+gray*ink+127)/255)<<shift;
    }
    rgb=mixed;
   }
   frame.b[k]=(DWORD(s.alpha)<<24)|rgb;
   if(s.alpha>=128)frame.a[k/8]&=~(128>>(k&7));
  }
 }
};
