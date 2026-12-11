# Make an SPI image variant with pad configuration bits of one pad flipped (SRAM image only, nothing permanent).
# usage: padvar.py in.bin out.bin GPIO18 oe_en=1 wl14=0 ...   names: oe_en out_en domain et25 wl13 wl14 wl21 wl22 wl30
import sys,os,struct
sys.argv,args=sys.argv[:1],sys.argv[1:]
sys.path.insert(0,os.path.dirname(__file__)); import padbits,pack
from bitgen import coords
src,dst,pad=args[:3]; ch=dict(a.split('=') for a in args[3:])
gx,gy=padbits.PADS[pad]; tiles=padbits.EAST if gx==31 else padbits.WEST; et,ebl=tiles[gy]
loc={'oe_en':(gy,gx,7,1),'out_en':(gy,gx,8,1),'domain':(gy,gx,4,26),'et25':(et,gx,ebl,25)}
for wl in (13,14,21,22,30): loc['wl%d'%wl]=(et,gx,ebl,wl)
w=padbits.words(src)
for k,v in ch.items():
    i,b=coords.trace_to_word_bit(*loc[k]); w[i]=(w[i]&~(1<<b))|(int(v)<<b)
axi=pack.raw_to_axi(w)
d=bytearray(open(src,'rb').read()); off=1280+4+36
d[off:off+45056]=struct.pack('<11264I',*axi)
open(dst,'wb').write(bytes(d))
