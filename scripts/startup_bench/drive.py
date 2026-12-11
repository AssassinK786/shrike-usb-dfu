# PIN_PROBE build control (via the CDC0 baud rate): drive.py N [mode]  -> RP GPIO N driven (mode 0 square, 1 low, 2 high; N=0 off)
#                                                    drive.py raw BAUD -> 8300 / 8301 vendor gpio_extender_14pin test, data high / low; 8302 off
import serial,glob,time,sys
p=[x for x in glob.glob('/dev/serial/by-id/*if00') if 'FTDI' not in x][0]
baud=int(sys.argv[2]) if sys.argv[1]=='raw' else 8000+int(sys.argv[1])+100*int(sys.argv[2] if len(sys.argv)>2 else 0)
s=serial.Serial(p,baud,timeout=0.2); s.dtr=True; time.sleep(0.4); s.close()
