#include "shape.h"
int main(){
 FILE *out=fopen("preview.bin","wb");if(!out)return 1;
 static Draw d;Motion m; Mask frame;
 V p;
 for(int i=0;i<750;i++){
  double t=i/150.;
  auto phase=[&](double start,double seconds){return smooth((t-start)/seconds);};
  double a=phase(.42,.30),b=phase(1.26,.44),c=phase(2.13,.91),f=phase(3.38,.27),g=phase(4.17,.28);
  p=V(97,108)+V(477,-23)*a+V(-249,48)*b+V(-151,-51)*c+V(359,48)*f+V(-436,-22)*g;
  p.y+=-35*sin(PI*a)+13*sin(PI*b)+8*sin(PI*c)-26*sin(PI*f)+33*sin(PI*g);
  m.update(p,(t>.84&&t<.93)||(t>1.74&&t<1.83)||(t>3.06&&t<3.15)||(t>4.58&&t<4.65),1./150.,true);
  if(i%3)continue;
  d.render(m,frame,54,true,true);
  int x=(int)round(p.x)-frame.hx,y=(int)round(p.y)-frame.hy;
  fwrite(&x,4,1,out);fwrite(&y,4,1,out);
  for(int j=0;j<N*N;j++)fputc(frame.b[j]&255,out);
 }
 fclose(out);return 0;
}
