# Procedural light field for the settings preview, generated offline using Pillow.
import math, random
from PIL import Image, ImageChops
from math import sin,cos,exp,pi
random.seed(310)
def grad(a,b,x):
 t=min(1,max(0,x));t=t*t*(3-2*t)
 return [p+(q-p)*t for p,q in zip(a,b)]
def make():
 W,H=480,630
 im=Image.new('RGB',(W,H))
 px=im.load()
 for j in range(H):
  for i in range(W):
   x=i/W;y=j/H
   r=math.hypot(x-.02,(y-.13)*1.3)
   col=grad([244,248,245],[146,205,255],(r-.10)/1.03)
   # Cold blue light folding across a sunlit mist
   a=y-.47+.34*x-.055*sin(5*x-.1)
   col=grad(col,[64,156,254],(a+.25)*2.75)
   col=grad(col,[31,102,215],(a-.0)*2.5)
   b=y-.76+.37*x-.066*sin(4.7*x+.3)
   col=grad(col,[170,232,255],exp(-((b+.068)/(.090+.06*x))**2)*.72)
   col=grad(col,[255,250,219],exp(-((b+.013)/(.046+.09*x))**2)*(.98-.2*x))
   col=grad(col,[255,193,130],exp(-((b-.016)/(.046+.04*x))**2)*(.92-.32*x))
   c=y-.816+.37*x-.066*sin(4.7*x+.3)
   col=grad(col,[36,87,163],(c+.061)/(.077+.06*x))
   col=grad(col,[9,28,57],(c+.022)/.195)
   col=grad(col,[6,15,31],c*2.5)
   px[i,j]=tuple(round(z) for z in col)
 im=im.resize((960,1260),Image.Resampling.BICUBIC)
 noise=Image.new('L',im.size);noise.putdata([round(random.gauss(127.5,3.25)) for k in range(im.width*im.height)])
 im=ImageChops.add(im,noise.convert('RGB'),1,-128)
 im.save('field.jpg',quality=92,subsampling=0,optimize=True)
make()
