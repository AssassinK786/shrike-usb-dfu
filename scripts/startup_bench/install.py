import os
# Install a UF2: BOOTSEL via stage-5 `boot` command or a 1200-baud touch on CDC0 (our firmware), Windows copy, usbipd re-attach.
# usage: install.py file.uf2 [stage5|ours]
import serial,glob,subprocess,time,sys
uf2,mode=sys.argv[1],(sys.argv[2] if len(sys.argv)>2 else 'ours')
def ports(): return [x for x in glob.glob('/dev/serial/by-id/*if00') if 'FTDI' not in x]
p=ports()[0]
if mode=='stage5':
    s=serial.Serial(p,115200,timeout=0.3); s.dtr=True; time.sleep(0.5); s.write(b'boot\n'); time.sleep(0.5); s.close()
else:
    s=serial.Serial(p,1200); time.sleep(0.3); s.close()
time.sleep(6)
r=subprocess.run(['timeout','60',os.path.expanduser('~/fpga-projects/shrike-usb-dfu/scripts/win_install.sh'),uf2],capture_output=True,text=True); print(r.stdout.strip(),r.stderr.strip()[:200])
time.sleep(8)
for i in range(12):
    if ports(): break
    subprocess.run('timeout 30 usbipd.exe attach --wsl --busid 4-1',shell=True,capture_output=True); time.sleep(3)
print('ports',ports())
