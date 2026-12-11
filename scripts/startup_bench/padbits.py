# Dump the pad-control configuration bits (the ones emit_sdc.derive_edge_iob_output_nvm_bits writes) of an SPI image
# for given pads, to compare open-flow and vendor images.   padbits.py img [img...]
import sys,struct,os
sys.path.insert(0,os.path.expanduser('~/ext/forgefpga-flow'))
os.environ.setdefault('FORGEFPGA',os.path.expanduser('~/ext/forgefpga-flow/db'))
from bitgen import coords
PADS={'GPIO18':(31,4),'GPIO17':(31,5),'GPIO16':(31,6),'GPIO4':(0,10),'GPIO3':(0,9),'GPIO5':(0,22),'GPIO6':(0,23)}
EAST={4:(4,9),5:(5,9),6:(6,9),8:(8,9),9:(8,10),22:(22,9),23:(22,10),24:(24,9),25:(24,10),26:(26,9),27:(27,9)}
WEST={6:(6,9),7:(6,10),8:(8,9),9:(8,10),10:(10,9),12:(12,9),22:(22,9),23:(22,10),24:(24,9),25:(24,10)}
sys.path.insert(0,os.path.expanduser('~/ext/forgefpga-flow/tools'))
import pack
def words(path):
    # SPI/MCU image words are in AXI order (permuted, bit-reversed); invert pack.raw_to_axi to get the raw words that
    # coords.trace_to_word_bit addresses.
    d=open(path,'rb').read(); off=1280+4+9*4
    axi=struct.unpack_from('<11264I',d,off)
    perm=pack._load_axi_perm(); raw=[0]*(11264*32)
    for i in range(11264*32):
        j=perm[i]
        if j!=-1: raw[j]=(axi[i//32]>>(31-i%32))&1
    out=[]
    for k in range(11264):
        w=0
        for b in range(32): w=w<<1|raw[k*32+b]
        out.append(struct.unpack('<I',struct.pack('>I',w))[0])
    return out
def wb(w,x,y,bl,wl):
    i,b=coords.trace_to_word_bit(x,y,bl,wl); return (w[i]>>b)&1
def dump(path):
    w=words(path); print('==',path)
    for name,(gx,gy) in PADS.items():
        tiles=EAST if gx==31 else WEST
        if gy not in tiles: continue
        et,ebl=tiles[gy]; shift=int(gx%3==1)
        v=[('oe_en(7,1)',wb(w,gy,gx,7,1)),('out_en(8,1)',wb(w,gy,gx,8,1)),('domain(4,26)',wb(w,gy,gx,4,26)),('(et,25)',wb(w,et,gx,ebl,25))]
        v+=[('wl%d'%wl,wb(w,et,gx,ebl,wl)) for wl in (13,14,21,22,30)]
        print(name,(gx,gy),' '.join('%s=%d'%t for t in v))
for p in sys.argv[1:]: dump(p)
