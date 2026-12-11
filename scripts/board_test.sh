#!/usr/bin/env bash
# Board test for a Shrike Lite running this firmware (1209:0001). NOT run in CI.
# Needs dfu-util, python3 with pyserial. Usage: scripts/board_test.sh
set -euo pipefail
cd "$(dirname "$0")/.."
B=fpga/build; ID=1209:0001
dfu() { dfu-util -d $ID "$@"; }
lsusb -d $ID >/dev/null || { echo "no $ID device: install build/shrike-usb-dfu.uf2 first"; exit 1; }
dfu -l | grep -E 'alt=0.*Flash|alt=1.*CRAM'
echo "== alt 1 CRAM: blink (FPGA LED should blink, not persistent)"
dfu -a 1 -D $B/blink/bitstream_spi.bin
read -rp "FPGA LED blinking once a second? [y/N] " a; [ "$a" = y ]
echo "== alt 0 Flash: uart_echo, then power cycle"
dfu -a 0 -D $B/uart_echo/bitstream_spi.bin
echo "Unplug and replug the board, press Enter"; read -r _
sleep 2
echo "== readback equals input"
dfu -a 0 -U /tmp/shrike_back.bin
cmp /tmp/shrike_back.bin $B/uart_echo/bitstream_spi.bin && echo readback OK
echo "== echo over both CDC ports"
python3 - <<'PY'
import glob, serial, os, time
ports = sorted(glob.glob('/dev/serial/by-id/*Shrike*if00*')) + sorted(glob.glob('/dev/serial/by-id/*Shrike*if02*'))
assert len(ports) == 2, ports
for p in ports:
    for baud in (9600, 115200):   # the echo design is fixed at 115200: expect the 115200 pass only
        s = serial.Serial(p, baud, timeout=1); s.dtr = True; time.sleep(0.2)
        data = os.urandom(256); s.write(data); got = s.read(256)
        print(p, baud, 'echo OK' if got == data else 'no echo (expected at 9600)')
        s.close()
PY
echo "== bad file rejection (each must fail with non-zero exit)"
python3 - <<'PY'
d = bytearray(open('fpga/build/blink/bitstream_spi.bin','rb').read())
b = bytearray(d); b[100] = 1; open('/tmp/shrike_bad_pre.bin','wb').write(b)
b = bytearray(d); b[1281] ^= 1; open('/tmp/shrike_bad_sync.bin','wb').write(b)
open('/tmp/shrike_bad_big.bin','wb').write(bytes(d) + bytes(64))
PY
for f in pre sync big; do
  if dfu -a 1 -D /tmp/shrike_bad_$f.bin; then echo "FAIL: $f accepted"; exit 1; else echo "OK: $f rejected"; fi
done
echo "== stored image still intact after rejected downloads"
dfu -a 0 -U /tmp/shrike_back2.bin; cmp /tmp/shrike_back2.bin $B/uart_echo/bitstream_spi.bin && echo OK
echo "== 1200 baud touch -> BOOTSEL (RPI-RP2 drive / 2e8a:0003)"
python3 -c "import serial,glob;serial.Serial(sorted(glob.glob('/dev/serial/by-id/*Shrike*if00*'))[0],1200).close()"
sleep 2; lsusb -d 2e8a:0003 && echo BOOTSEL OK
