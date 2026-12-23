import os
import subprocess,glob,serial,time,sys,re,collections
DFU=os.path.expanduser('~/tools/dfu-util/bin/dfu-util')
img=sys.argv[1]; N=int(sys.argv[2]); tag=sys.argv[3]
res=[]
var=int(sys.argv[4]) if len(sys.argv)>4 else 0
GAP=float(sys.argv[5]) if len(sys.argv)>5 else 0
def setvar():
    p=[x for x in glob.glob('/dev/serial/by-id/*if00') if 'FTDI' not in x]
    c=serial.Serial(p[0],7000+var,timeout=0.2); c.dtr=True; time.sleep(0.3); c.close()
setvar()
ok=0
for k in range(N):
    r=subprocess.run([DFU,'-d','2e8a:000a','-a','1','-D',img],capture_output=True,text=True)
    if r.returncode!=0: print(k,'DFUFAIL',r.stdout[-120:],r.stderr[-120:],flush=True); res.append(None); continue
    time.sleep(5.5)
    line=''
    for att in range(4):
        try:
            p=[x for x in glob.glob('/dev/serial/by-id/*if00') if 'FTDI' not in x]
            s_=serial.Serial(p[0],115200,timeout=0.3); s_.dtr=True
            t=time.time(); buf=b''
            while time.time()-t<3 and b'\n' not in buf[buf.find(b'R '):] : buf+=s_.read(64)
            s_.close()
            ll=[l for l in buf.replace(b'\x00',b'').decode(errors='replace').split('\n') if l.startswith('R ')][:1]
            if ll and re.match(r'R \d+ \d+ \d+$',ll[0].strip()): line=ll[0].strip(); break
        except Exception as e: line='ERR '+str(e); time.sleep(1)
    if not line: print('  rawbuf',repr(buf[-80:]), [x for x in glob.glob('/dev/serial/by-id/*')], flush=True)
    m=re.match(r'R (\d+) (\d+) (\d+)',line)
    res.append((int(m.group(2)),int(m.group(3))) if m else line)
    m2=re.match(r'R \d+ (\d+) (\d+)',line); good=bool(m2) and int(m2.group(1))>=3; ok+=good
    print(tag,k,line,'RUN' if good else 'frozen',flush=True); time.sleep(GAP)
print('START',tag,ok,'/',N)
