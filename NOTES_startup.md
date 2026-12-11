# Fabric start rate: loader vs bitstream (2026-12-11, Shrike Lite)

## Result
Start rate = fabric running after a load (fabric observed from the RP2040, see Procedure). Every load is a full EN/PWR power cycle.

| Loader \ bitstream | vendor counter_4bit.bin (Go Configure) | open flow fpga/cnt4 (same behaviour, GPIO3-6) |
|---|---|---|
| Official MicroPython `shrike.flash` (100 ms settle) | 0/30 | 0/30 (uart_echo: 0/6) |
| ShrikeFlash, Arduino (stage5 firmware, SPI-echo check) | not measured (stage5 holds only open images) | 25/25 (spi_echo) |
| Ours, original (one power cycle) | 7/20 | 6/20 |
| Ours, two power cycles (fix, now default) | 20/20 | 20/20 |

Boot-time config from stored flash image (alt 0), fixed firmware: 4/4 readable reboots ran (3 more could not be read: usbipd re-attach failed, no fabric information). Before the fix: 0/6.

Conclusion: the loader is at fault, not the open-flow bitstreams. Our loader gives the same rate on the vendor image (35%) and the open image (30%).
The failures are strictly periodic: fail, fail, run, fail, fail, run ... within one firmware boot, regardless of delay between loads (tested 30 s gap), phase differs between firmware installs. Not statistical.
Fix: power-cycle twice (SS/EN/PWR low 100 ms, EN/PWR high 100 ms, repeated), which is what ShrikeFlash effectively does (sketch calls reset(), flash() calls reset() again, plus 500 ms SS low). Variants that did NOT help (9 loads each, 3/9 = baseline): SPI pins driven during power-up, vendor pin state afterwards (SS high output, SPI block kept), +500 ms with SS low, 500 ms off time, 500 ms on time, 200 SPI frames after the image. Two cycles: 9/9, then 20/20 + 20/20.
Why two cycles is needed is not understood (possibly the first power-up after a run does not reset the fabric reliably). The official MicroPython loader (single cycle) is dead on this board at 0/60+; a double-reset MicroPython loader was NOT tested. No header/trailer diff between vendor and open images was needed. Open flow untouched.
The "~30 s unplug" note is not needed: a 35 s EN/PWR-low gap did not recover MicroPython, but a second power cycle recovers our loader on the next load.

## Vendor sequences
- MicroPython (shrike.flash, frozen in the UF2; source equals archive/shrike_micropy/shrike_fpga.py): reset() = PWR low; then SS,EN,PWR low; sleep 100 ms; EN,PWR high; 100 ms; SS high; 2 ms; SS low; SPI(0) 1.6 MHz mode 0 MSB, one write of the whole file; SS high; 100 ms. SPI object (GPIO2/3/0) stays on the SPI block, SS stays an output (high).
- ShrikeFlash (shrike_rtos/stage5_lite/.pio/libdeps/.../Shrike.cpp): begin(): SS high, EN/PWR low, SPI.begin() (pins on SPI block already). reset(): SS,EN,PWR low 100 ms; EN,PWR high 100 ms. flash(): reset() again, delay 500 ms (SS low), SS high 2 ms, SS low, SPI transfer in place (1.6 MHz mode 0), SS high, 100 ms. stage5 additionally calls reset() before flash(), i.e. three cycles.
- Ours before: one cycle (100/100), SS pulse 2 ms, stream, SS high, 100 ms.

## Procedure
Observation: the 4-bit counter outputs on FPGA GPIO3,4,5,6 = RP GPIO2,1,3,0. After a load pulse RP GPIO14 (nreset) low 200 ms then high, GPIO15 high (vendor example), sample the four pins for 4 s. Running = at least 3 value changes (cnt4: ~49 changes, 16 values; vendor counter: 5 changes); frozen = 1.
- Vendor MicroPython: board with backup/official_micropython_lite.uf2 (installed via Windows UF2 copy; it is 2e8a:0005, not bound in usbipd, so reached through the user's serial hub as ~/ttyCOM3). scripts/startup_bench/mp.py (raw REPL put/exec), vend.py on the board (`vend.trial(file, n)` = shrike.flash + probe).
- Ours: firmware built with `-DTEST_ID_2E8A=ON -DCOUNTER_PROBE=ON` (build_cp). scripts/startup_bench/ours.py image N tag variant gap: `dfu-util -a 1 -D image`, then the firmware samples non-blocking and reports `R <loads> <changes> <values>` on CDC0. Loader variants are selected by opening CDC0 at baud 7000+mask (slg_variant bits: 1 SPI early, 2 two resets, 4 vendor pin state, 8 +500 ms, 16 SPI frames, 32 off 500 ms, 64 on 500 ms, 128 force single reset).
- ShrikeFlash: stage5 firmware, `load` command, parse next report line (byte errors 0 and payload > 0): scripts/startup_bench/s5load.py. Images: fpga/build/cnt4/bitstream_spi.bin (new design fpga/cnt4.v/.pins), vendor examples/counter_4bit/bitstream/counter_4bit.bin.
- Boot test: scripts/startup_bench/boot.py (BOOTSEL via picotool -f -u, reinstall same UF2 via Windows to reboot, since `picotool reboot -f` is a no-op on our firmware).
Code changes (uncommitted): src/slg47910.c (SLG_RESETS default 2, SLG_SETTLE_US, probe variants), src/port_rp2040.c, src/main.c, src/uart_bridge.c, src/fpga.h (probe hooks, COUNTER_PROBE only), CMakeLists.txt, tests/test_core.c (expected pin log has two cycles).
Board end state: original stage5 firmware (backup/original_stage5_lite_firmware.uf2), verified: spi_echo, byte errors 0.
