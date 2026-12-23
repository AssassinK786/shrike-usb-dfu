import os
# GPIO17/18 retest, PIN_PROBE build: per load, report edges/high% on RP GPIO1 (FPGA GPIO4), GPIO14 (FPGA GPIO18),
# GPIO15 (FPGA GPIO17) with pull-down (PD), pull-up (PU), none (NP); g2/g3 = fabric-running indicator (FPGA GPIO3/5).
# usage: pin1.py image N tag
import subprocess,glob,serial,time,sys,re
DFU=os.path.expanduser('~/tools/dfu-util/bin/dfu-util')
img,N,tag=sys.argv[1],int(sys.argv[2]),sys.argv[3]
def port0(): return [x for x in glob.glob('/dev/serial/by-id/*if00') if 'FTDI' not in x][0]
last=None
for k in range(N):
    r=subprocess.run([DFU,'-d','2e8a:000a','-a','1','-D',img],capture_output=True,text=True)
    if r.returncode!=0: print(tag,k,'DFUFAIL',flush=True); continue
    time.sleep(3)
    s=serial.Serial(port0(),115200,timeout=0.3); s.dtr=True
    t=time.time(); buf=b''
    while time.time()-t<7: buf+=s.read(200)
    s.close()
    ls=[l.strip() for l in buf.replace(b'\x00',b'').decode(errors='replace').split('\n') if l.startswith('C') and l.strip().endswith('|')]
    if not ls: print(tag,k,'NOLINE',repr(buf[-60:]),flush=True); continue
    l=ls[-1]; m=re.match(r'C(\d+) (?:D[\d/]+ X\d+:[0-9a-f]+ )?',l); cfg=int(m.group(1))
    pd=re.search(r'PD g1:(\d+)/(\d+) g14:(\d+)/(\d+) g15:(\d+)/(\d+) g2:(\d+) g3:(\d+)',l)
    pu=re.search(r'PU g1:(\d+)/(\d+) g14:(\d+)/(\d+) g15:(\d+)/(\d+)',l)
    npu=re.search(r'NP g1:(\d+)/(\d+) g14:(\d+)/(\d+) g15:(\d+)/(\d+)',l)
    run=pd and (int(pd.group(7))>=3 or int(pd.group(8))>=3)
    print(tag,k,'cfg',cfg,'(+%s)'%('?' if last is None else cfg-last),'RUN' if run else 'frozen',l,flush=True); last=cfg
