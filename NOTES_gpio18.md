# FPGA GPIO17/18 -> RP2040 GPIO15/14 retest, with reliable FPGA start-up (2026-12-11, Shrike Lite)

## Conclusion
The earlier failures were NOT start-up failures. With the fixed loader (two power cycles, 20/20 starts earlier, 100 percent here) and the fabric confirmed running on every load, FPGA GPIO17 and GPIO18 still never drive the RP2040 GPIO15/GPIO14 nets, and CDC1 receive does not work (0/10).
It is not a pad/OE configuration bit of the open flow: the **vendor's own gpio_extender_14pin.bin, driven with the vendor SPI protocol, does not drive GPIO17/18 either**, while it drives all of GPIO0/1/2/7/8-15 (read back low when driven low). So the cause is outside what any SRAM bitstream controls on this board: board wiring or a property of the GPIO16-18 pad group (e.g. an OTP/NVM-level setting, which we must not touch). Not isolated further. The RP2040 -> FPGA direction on GPIO17 works (gin test).

## Setup
- Firmware: default loader (SLG_RESETS=2). `build_echo` = `-DTEST_ID_2E8A=ON -DCOUNTER_PROBE=ON -DCP_NO_NRESET=ON` (new option: the probe leaves GPIO14/15 alone; reports `R <cfg> <changes> <values>` for the 4-bit pattern on RP GPIO2,1,3,0). `build_probe` = `-DPIN_PROBE=ON -DTEST_ID_2E8A=ON` (every second: `C<cfg> D<drive>/<mode> X<spi>:<readback>`, then per pull-down/pull-up/none phase: edges/high% of RP GPIO1, 14, 15 and edges of RP GPIO2, 3 over 20000 samples). New probe hooks via the CDC0 baud (8000+n drives RP GPIO n square/low/high; 8300-8304 speak the vendor gpio_extender_14pin SPI protocol).
- Fabric-running indicator in every new design: counter outputs on FPGA GPIO3 and GPIO5 (RP GPIO2/3), known-good pads. "RUN" below = >= 3 edges there (always ~468 / ~1870 per probe round). Designs: fpga/uart_echo_c, gp18, gp17, gp18c, goe18, goe17, gin (+ the earlier o18_s*, which have GPIO4 as indicator).
- Scripts: scripts/startup_bench/echo1.py (echo + fabric check), pin1.py (pin probe per load), drive.py, padbits.py (dump pad config bits of any SPI image, incl. vendor), padvar.py (flip pad bits in an image, SRAM only). The echo design needs one byte at a time (one-byte holding register), so bytes are sent 2 ms apart.

## 1. uart_echo_c, 10 loads (CDC1 echo, 64 random bytes; CDC0 echo as control)
| load | cfg | fabric | CDC1 echo | CDC0 echo (control) |
|---|---|---|---|---|
| 0-9 | 23-32 | RUN 10/10 (~880000 changes, 4 values) | 0/64 bytes back, every load (0 bytes received) | 64/64 every load |
Result 0/10 on CDC1. (Two more loads before: also 0.) The same CDC0 path that works on this image shows the fabric, the loader and the echo logic are fine.

## 2. GPIO17/18 output tests (PIN_PROBE build; RP GPIO14 <- FPGA GPIO18, RP GPIO15 <- FPGA GPIO17; probed with pull-down, pull-up, none)
| design | what | loads | fabric | GPIO4 control (RP GPIO1) | RP GPIO14 / GPIO15 |
|---|---|---|---|---|---|
| gp18c | plain output GPIO18 + GPIO4 same signal | 6 | RUN 6/6 | 935 edges (toggling) | 0 edges, low with PD, high with PU: undriven |
| gp18 | plain output GPIO18 | 5 | RUN 5/5 | - | 0 edges, undriven |
| gp17 | plain output GPIO17 | 5 | RUN 5/5 | - | 0 edges, undriven |
| goe18 (seeds 6, 12) | inout GPIO18, registered OE held 1 (data/OE branches 2/0 and 3/0) + GPIO4 | 3+3 | RUN 6/6 | 935 edges | 0 edges, undriven |
| goe17 (seeds 2, 8) | inout GPIO17, registered OE held 1 (branches 2/0 and 0/2) + GPIO4 | 3+3 | RUN 6/6 | 935 edges | 0 edges, undriven |
| o18_s2, s5, s10 | earlier plain GPIO18 designs, data branch 1, 3, 2 | 3 each | GPIO4 toggling 3723 edges | yes | 0 edges, undriven |
| var v1, v2, v3, v6 | gp18c image with pad bits flipped in SRAM: wl14=0 (east analogue of the west extra bit), oe_en=1, both, et25=1 | 2 each | RUN 8/8 | yes | 0 edges, undriven |
The seeds were chosen to get all four data branches and to get past the flow's "data and enable on A and B" refusal (default seeds 1-3 fail for p17/p18; ran flow with other seeds, scripts/startup_bench/flow_seed.sh, SEEDV=<seed> ENGINE=native bash flow_seed.sh top pins outdir src.v).
Pad config (scripts/startup_bench/padbits.py): the GPIO18/17 bits written by the open flow are the same pattern as for the working west pads (GPIO4/3/5/6): oe_en 0, out_en 1, domain 0, et25 0, lane bits per the shared branch. In the board test GPIO4 toggles and GPIO18 does not with identical bits, so no obvious missing bit in the emitted config.

## 3. Vendor reference (no MCU protocol needed beyond SPI writes): examples/gpio_extender_14pin/bitstream/gpio_extender_14pin.bin
SPI protocol from the vendor README, sent by the PIN_PROBE build (500 kHz, CS on RP GPIO1). Readback = 14 pin states through the FPGA pad input path (0x3fff = all high). The vendor image runs (SPI answers, writes land).
| test (3 loads, identical each) | readback | RP GPIO14 / GPIO15 |
|---|---|---|
| bit0 (GPIO0) + bits 12,13 (GPIO17,18) outputs, data 1 | 0x3fff | PD read low, undriven |
| same, data 0 | 0x3ffe: bit0 follows (driven low reads 0), bits 12,13 stay 1 | PU read high, undriven |
| all 14 outputs, data 1 | 0x3fff | undriven |
| all 14 outputs, data 0 | 0x3000: bits 0-11 read 0, **bits 12,13 (GPIO17/18) still read 1** | undriven |
So with the vendor bitstream the pads GPIO0,1,2,7,8,9,10,11,12,13,14,15 drive low, GPIO17 and GPIO18 do not: same behaviour as the open flow.

## 4. Input direction (design gin: GPIO17, GPIO18 inputs echoed on GPIO5/GPIO3)
- RP GPIO15 square wave -> FPGA GPIO17 seen (RP GPIO3 1250 edges, 3 loads): the net is wired and the east pad's input works.
- RP GPIO18 net: driving RP GPIO14 (square, static low, static high) always reads back high at RP GPIO14 itself and the FPGA never sees edges; RP GPIO15 driven low reads low. Unexplained asymmetry (checked with blink, gp17, gin loaded; RP GPIO14 as plain input with pull-down reads low). Not resolved; possibly RP14 specific or a weak keeper on the FPGA pad.

## Board state
Original stage-5 firmware (backup/original_stage5_lite_firmware.uf2, sha256 82d0bc2a...) reinstalled and verified: 2/2 `load` runs, spi_echo, byte errors 0, LED errors 0. FPGA OTP never touched (SRAM loads only). Nothing committed or pushed.

## Code changes (uncommitted)
src/main.c (PIN_PROBE: cfg count, g2/g3, drive and vendor-SPI hooks; COUNTER_PROBE: CP_NO_NRESET), src/uart_bridge.c (baud hooks, test builds only), CMakeLists.txt (CP_NO_NRESET). Default build unchanged and builds with -Werror.

## Bench measurements 2026-12-11 (multimeter on J2, GND = J2-13)

Power off: F18-GND 47.1 k, F0-GND ~40 k (normal pad); IO14-F18 (R7) ~1 ohm; F18-3.3V MOhm (no short).

Powered, probe firmware (CDC0 baud 8000+n+100*mode held open; 8400 = FPGA EN/PWR low):

| State | F18 (= RP GPIO14) | F17 (= RP GPIO15) |
|---|---|---|
| stage-5, spi_echo running, nothing driving | 0.90 V | 0.91 V |
| RP GPIO14 driven high, FPGA on | 3.2 V | 0.8-0.9 V |
| RP GPIO14 driven low, FPGA on | 0.7-0.85 V | 0.85-1.0 V |
| RP GPIO14 driven low, FPGA powered off | 0.7-0.8 V | 0.9-1.0 V |
| RP GPIO15 driven low, FPGA powered off | 0.9 V | **0.0 V** |

Conclusion: RP2040 GPIO14 cannot pull its line low (0.7-0.8 V even with the FPGA unpowered), while GPIO15 pulls
to 0.0 V. The RP2040 GPIO14 pad's low-side drive is weak or damaged; this explains "GPIO14 driven low reads high".
It is separate from the FPGA side: FPGA GPIO17 also never drove RP GPIO15, whose pad is healthy, so the FPGA
GPIO17/18 outputs not driving (also seen with the vendor gpio_extender_14pin image) is still open (issue #155).
Bench option added: PIN_PROBE baud 8400 = FPGA power off (src/uart_bridge.c).
