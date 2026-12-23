# GPIO17/18 retest: N loads of an image (dfu alt 1), per load: fabric-running line "R <cfg> <changes> <distinct>"
# from the COUNTER_PROBE build (CP_NO_NRESET) and a 64+ byte echo on CDC1 (and CDC0 as control).
# usage: echo1.py image N tag [nbytes]
import re as _re,subprocess,glob,serial,time,sys,re,os
DFU=os.path.expanduser('~/tools/dfu-util/bin/dfu-util')
img,N,tag=sys.argv[1],int(sys.argv[2]),sys.argv[3]; NB=int(sys.argv[4]) if len(sys.argv)>4 else 64
def port(n): 
    p=[x for x in glob.glob('/dev/serial/by-id/*if0%d'%(2*n)) if 'FTDI' not in x]; return p[0]
RL=[]
def echo(n):
    # one byte at a time (the echo design has a one-byte holding register), 2 ms apart; ports opened 0.5 s before
    s=serial.Serial(port(n),115200,timeout=0.05); s.dtr=True; time.sleep(0.5); s.reset_input_buffer()
    d=os.urandom(NB); g=b''
    for b in d:
        s.write(bytes([b])); time.sleep(0.002); g+=s.read(16)
    t=time.time()
    while time.time()-t<1.0 and len(g)<NB+400: g+=s.read(64)
    s.close(); RL.extend(_re.findall(rb'R \d+ \d+ \d+',g)); g=_re.sub(rb'R \d+ \d+ \d+\r\n',b'',g)
    return (NB if g==d else sum(1 for a,b in zip(d,g) if a==b)), len(g)
ok1=0
for k in range(N):
    r=subprocess.run([DFU,'-d','2e8a:000a','-a','1','-D',img],capture_output=True,text=True)
    if r.returncode!=0: print(tag,k,'DFUFAIL',flush=True); continue
    time.sleep(5.5)
    e1=e0=None; line=''; RL.clear()
    try: e1=echo(1); e0=echo(0)
    except Exception as ex: line='ERR '+str(ex)
    for att in range(4):
        if RL: break
        try:
            s=serial.Serial(port(0),115200,timeout=0.3); s.dtr=True
            t=time.time(); buf=b''
            while time.time()-t<3 and not RL: 
                buf+=s.read(64); RL.extend(_re.findall(rb'R \d+ \d+ \d+',buf))
            s.close()
        except Exception as ex: line='ERR '+str(ex); time.sleep(1)
    if RL: line=RL[-1].decode()
    m=re.match(r'R (\d+) (\d+) (\d+)',line); run=bool(m) and int(m.group(2))>=3
    ok=e1 is not None and e1[0]==NB
    ok1+=ok
    print(tag,k,line,'RUN' if run else 'frozen','CDC1',e1,'CDC0',e0,flush=True)
print('SUMMARY',tag,'CDC1 echo ok',ok1,'/',N)
