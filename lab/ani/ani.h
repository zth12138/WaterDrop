#pragma once
#include <vector>

// Identical playback and source pixels for every group. Only the transparent
// border changes. A14 reproduces the A12 resource from 5.36.
struct Variant {
 int side;
 const wchar_t *label;
};
const Variant plan[]={
 {192,L"A14    192 × 192    对照"},
 {240,L"A15    240 × 240"},
 {248,L"A16    248 × 248"},
 {256,L"A17    256 × 256"}
};
const int firstGroup=14,groupCount=sizeof(plan)/sizeof(plan[0]);
const int lastGroup=firstGroup+groupCount-1,controlGroup=firstGroup,jiffies=600;
bool validGroup(int id){return id>=firstGroup&&id<=lastGroup;}

struct Ani {
 std::vector<BYTE> bytes;
 int side=N,hx=0,hy=0;
 bool allowed=false;
 void u16(unsigned v){bytes.push_back(BYTE(v));bytes.push_back(BYTE(v>>8));}
 void u32(unsigned v){u16(v);u16(v>>16);}
 void tag(const char *name){bytes.insert(bytes.end(),name,name+4);}
 size_t chunk(const char *name){
  tag(name);size_t at=bytes.size();u32(0);return at;
 }
 void end(size_t at){
  unsigned len=unsigned(bytes.size()-at-4);
  for(int i=0;i<4;i++)bytes[at+i]=BYTE(len>>(8*i));
  if(len&1)bytes.push_back(0);
 }
 void icon(const Mask &m){
  const int pad=(side-N)/2;
  const int stride=((side+31)/32)*4; // 1-bit AND rows are DWORD-aligned.
  const int dib=40+side*side*4+stride*side;
  size_t f=chunk("icon");
  u16(0);u16(2);u16(1);
  // A zero directory byte encodes 256. The DIB still uses the full size.
  const unsigned extent=side==256?0:side;
  u16(extent*257);u16(0);u16(hx);u16(hy);u32(dib);u32(22);
  u32(40);u32(side);u32(side*2);u16(1);u16(32);
  u32(BI_RGB);u32(dib-40);u32(0);u32(0);u32(0);u32(0);
  size_t pixels=bytes.size();
  bytes.resize(pixels+side*side*4,0);
  size_t mask=bytes.size();
  bytes.resize(mask+stride*side,0xff);
  for(int y=0;y<N;++y){
   int dst=side-1-(y+pad);
   memcpy(bytes.data()+pixels+(dst*side+pad)*4,m.b+y*N,N*4);
   // The 248px variant has a 28px inset, halfway through a mask byte.
   BYTE *out=bytes.data()+mask+dst*stride;
   for(int x=0;x<N;++x){
    if(!(m.a[y*STR+x/8]&(0x80>>(x&7))))
     out[(x+pad)/8]&=BYTE(~(0x80>>((x+pad)&7)));
   }
  }
  end(f);
 }
 bool build(const Mask &m,const Variant &v){
  side=v.side;
  if(side<N||side>256||(side-N)%2)return false;
  int pad=(side-N)/2;
  hx=m.hx+pad;hy=m.hy+pad;
  bytes.clear();
  size_t riff=chunk("RIFF");tag("ACON");
  size_t header=chunk("anih");
  u32(36);u32(2);u32(2);u32(0);u32(0);u32(0);u32(0);
  u32(jiffies);u32(3);end(header); // AF_ICON | AF_SEQUENCE
  size_t seq=chunk("seq ");
  u32(0);u32(1);
  end(seq);
  size_t list=chunk("LIST");tag("fram");
  icon(m);icon(m);
  end(list);end(riff);return true;
 }
 HCURSOR create()const{
  std::vector<BYTE> copy=bytes;
  return (HCURSOR)CreateIconFromResourceEx(copy.data(),DWORD(copy.size()),FALSE,0x30000,side,side,0);
 }
};
Ani resources[groupCount];
