import serial,time,glob,sys,re
p=glob.glob('/dev/serial/by-id/*Pico*if00')[0]
s=serial.Serial(p,115200,timeout=0.3); s.dtr=True
N=int(sys.argv[1]); cmd=sys.argv[2].encode()
def lines_for(sec):
    t=time.time(); b=b''
    while time.time()-t<sec: b+=s.read(512)
    return b.decode(errors='replace').split('\n')
lines_for(1)
ok=0
for k in range(N):
    s.write(cmd+b'\n')
    L=lines_for(9)
    li=[i for i,l in enumerate(L) if 'FPGA load' in l]
    rep=[l for l in L[li[0]+1:] if 'byte errors' in l] if li else []
    r=rep[0] if rep else ''
    m=re.search(r'(\d+) B/s payload.*byte errors (\d+).*LED errors (\d+)',r)
    good= bool(m) and int(m.group(1))>0 and m.group(2)=='0' and m.group(3)=='0'
    ok+=good
    print(k,'OK' if good else 'FAIL',(L[li[0]].strip()[:90] if li else 'noload'),'|',r.strip()[:140],flush=True)
print('START',ok,'/',N)
