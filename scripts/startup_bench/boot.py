import os
import subprocess,glob,serial,time,re,sys
P=os.path.expanduser('~/tools/picotool-build/picotool')
ok=0; N=int(sys.argv[1])
for k in range(N):
    subprocess.run([P,'reboot','-f','-u'],capture_output=True,text=True); time.sleep(4)
    subprocess.run(['timeout','60',os.path.expanduser('~/fpga-projects/shrike-usb-dfu/scripts/win_install.sh'),os.path.expanduser('~/fpga-projects/shrike-usb-dfu/build_cp/shrike-usb-dfu.uf2')],capture_output=True); time.sleep(8)
    for i in range(10):
        subprocess.run('timeout 30 usbipd.exe attach --wsl --busid 4-1',shell=True,capture_output=True); time.sleep(3)
        if glob.glob('/dev/serial/by-id/*shrike*if00'): break
    # usbipd reattach may be needed after reboot
    for i in range(6):
        if glob.glob('/dev/serial/by-id/*if00') and any('shrike' in x for x in glob.glob('/dev/serial/by-id/*if00')): break
        subprocess.run('timeout 30 usbipd.exe attach --wsl --busid 4-1',shell=True,capture_output=True); time.sleep(2)
    time.sleep(3)
    line=''
    for att in range(10):
        try:
            p=[x for x in glob.glob('/dev/serial/by-id/*if00') if 'FTDI' not in x]
            s=serial.Serial(p[0],115200,timeout=0.3); s.dtr=True
            t=time.time(); buf=b''
            while time.time()-t<3 and b'\n' not in buf[buf.find(b'R '):]: buf+=s.read(64)
            s.close()
            ll=[l for l in buf.replace(b'\x00',b'').decode(errors='replace').split('\n') if re.match(r'R \d+ \d+ \d+$',l.strip())][:1]
            if ll: line=ll[0].strip(); break
        except Exception as e: line='ERR '+str(e); time.sleep(1)
    m=re.match(r'R (\d+) (\d+) (\d+)',line); good=bool(m) and int(m.group(2))>=3; ok+=good
    print('boot',k,line,'RUN' if good else 'frozen',flush=True)
print('START boot',ok,'/',N)
