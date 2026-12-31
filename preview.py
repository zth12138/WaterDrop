from PIL import Image,ImageDraw
import struct
from pathlib import Path
W,H=704,226
N=192
bg=Image.new("RGB",(W,H),(248,248,246))
d=ImageDraw.Draw(bg)
d.polygon([(269,0),(512,0),(443,H),(200,H)],fill=(127,201,254))
d.polygon([(512,0),(W,0),(W,H),(443,H)],fill=(23,27,35))
raw=Path('preview.bin').read_bytes()
frames=[]
pal=Image.new("P",(1,1))
base=[(248,248,246),(127,201,254),(23,27,35)]
colors=[]
for v in base:
 for i in [*range(0,255,4),255]:
  colors.append([k^i for k in v])
pal.putpalette(sum(colors,[])+[0]*(768-3*len(colors)))
for j in range(250):
 pos=j*(N*N+8)
 x,y=struct.unpack_from('<ii',raw,pos)
 im=bg.copy()
 for i,c in enumerate(raw[pos+8:pos+8+N*N]):
  if not c: continue
  xx,yy=x+i%N,y+i//N
  assert 0<=xx<W and 0<=yy<H
  im.putpixel((xx,yy),tuple(k^c for k in im.getpixel((xx,yy))))
 frames.append(im.quantize(palette=pal,dither=Image.Dither.NONE))
frames[0].save('Waterdrop-preview.gif',save_all=True,append_images=frames[1:],duration=20,loop=0,disposal=1,optimize=False)
sample=Image.new('RGB',(W,H*4))
for i,j in enumerate([0,28,45,51]):sample.paste(frames[j],(0,H*i))
sample.save("review.png")
