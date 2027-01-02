#pragma once
#include "shape.h"

// Keep rendering, desktop sampling and the preview in the original N x N
// coordinates. Only A's native resource has the transparent inset from A16.
const int aniSide=248;
const int aniInset=(aniSide-N)/2;
static_assert(N==192 && aniInset==28,"Check the A16 layout after changing the renderer");

template<int Side>
struct NativeCursor {
 enum {
  inset=(Side-N)/2, stride=((Side+31)/32)*4, colorBytes=Side*Side*4,
  dibBytes=40+colorBytes+stride*Side, iconBytes=22+dibBytes,
  frameBytes=8+iconBytes, prefix=68+(inset?16:0), total=prefix+2*frameBytes
 };
 static_assert(Side==N||Side==aniSide,"Unsupported cursor canvas");
 alignas(4) BYTE data[total];
 int pos;
 DWORD encodedRevision=0;
 bool headerValid=false,encoded=false;

 void put16(unsigned n){data[pos++]=BYTE(n);data[pos++]=BYTE(n>>8);}
 void put32(unsigned n){put16(n);put16(n>>16);}
 void tag(const char *s){memcpy(data+pos,s,4);pos+=4;}
 NativeCursor():pos(0){
  tag("RIFF");put32(total-8);tag("ACON");
  // RIFF's chunk length and ANIHEADER.cbSizeOf are two separate DWORDs.
  // The first word of the payload must repeat the 36-byte length.
  const DWORD header[]={36,2,2,0,0,0,0,600,inset?3u:1u};
  static_assert(sizeof(header)==36,"ANIHEADER requires nine DWORDs");
  tag("anih");put32(sizeof(header));
  for(DWORD word:header)put32(word);
  if(inset){tag("seq ");put32(8);put32(0);put32(1);}
  tag("LIST");put32(4+2*frameBytes);tag("fram");
  headerValid=pos==prefix;
  // A's fixed border never needs to be repainted. Zero BGRA plus AND=1
  // is transparent for both alpha and native XOR cursors.
  if(inset){
   BYTE *color=data+prefix+8+22+40;
   memset(color,0,colorBytes);
   memset(color+colorBytes,0xff,stride*Side);
  }
 }

 void raster(const Mask &m){
  BYTE *color=data+pos,*mask=color+colorBytes;
  for(int y=0;y<N;++y){
   int dst=Side-1-(y+inset);
   memcpy(color+(dst*Side+inset)*4,m.b+y*N,N*4);
   const BYTE *src=m.a+y*STR;
   BYTE *out=mask+dst*stride+inset/8;
   if(!(inset&7)){memcpy(out,src,STR);continue;}
   // AND pixels are MSB first. A 28px inset starts halfway through byte 3.
   // Write both boundary nibbles even when a long tail retracts.
   unsigned prev=0xff;
   for(int j=0;j<STR;++j){
    out[j]=BYTE(((prev<<8)|src[j])>>(inset&7));
    prev=src[j];
   }
   out[STR]=BYTE(((prev<<8)|0xff)>>(inset&7));
  }
  pos+=colorBytes+stride*Side;
 }

 HCURSOR make(const Mask &m,bool single,DWORD revision){
  if((inset&&single)||(!single&&!headerValid)){
   SetLastError(ERROR_INVALID_DATA);return NULL;
  }
  // A publishes the same rendered revision to several slots. Reuse only
  // the encoded bytes. SetSystemCursor consumes a fresh handle each time.
  if(!inset||!encoded||revision!=encodedRevision){
   pos=prefix;
   if(single){
    put16(m.hx);put16(m.hy);
   }else{
    tag("icon");put32(iconBytes);
    put16(0);put16(2);put16(1);
    put16(Side*257);put16(0);put16(m.hx+inset);put16(m.hy+inset);
    put32(dibBytes);put32(22);
   }
   put32(40);put32(Side);put32(Side*2);put16(1);put16(32);
   put32(BI_RGB);put32(dibBytes-40);put32(0);put32(0);put32(0);put32(0);
   raster(m);
   if(single){
    if(pos!=prefix+4+dibBytes){SetLastError(ERROR_INVALID_DATA);return NULL;}
    return (HCURSOR)CreateIconFromResourceEx(data+prefix,4+dibBytes,FALSE,0x30000,Side,Side,0);
   }
   if(pos!=prefix+frameBytes){SetLastError(ERROR_INVALID_DATA);return NULL;}
   memcpy(data+pos,data+prefix,frameBytes);
   encodedRevision=revision;encoded=true;
  }
  return (HCURSOR)CreateIconFromResourceEx(data,total,FALSE,0x30000,Side,Side,0);
 }
};

