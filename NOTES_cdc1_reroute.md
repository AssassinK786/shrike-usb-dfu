# CDC1 receive rerouted to FPGA GPIO3 -> RP2040 GPIO2 (2026-12-11, Shrike Lite)

## Net survey (PCB v1_r0.5 Shrike-lite.kicad_pcb, pads of U4 RP2040 vs U5 SLG47910; schematic labels checked too)
Only these nets join the two chips (everything else on F_GPIO0-15 goes to the headers only):
| net | RP2040 | FPGA | use |
|---|---|---|---|
| EN | GPIO13 | EN | power sequencing (RP -> FPGA) |
| PWR | GPIO12 | PWR | power sequencing (RP -> FPGA) |
| F_SPI_CLK | GPIO2 | GPIO3 | SPI SCK at config; afterwards FREE. Proven FPGA output (counter indicator) |
| F_SPI_CS (CS1) | GPIO1 | GPIO4 | SS at config; CDC0 FPGA TX -> RP uart0 RX |
| F_SPI_SI | GPIO3 | GPIO5 | MOSI at config; afterwards FREE. Proven FPGA output |
| F_SPI_SO | GPIO0 | GPIO6 | MISO at config; CDC0 RP TX -> FPGA RX |
| R8 (0 ohm) | GPIO15 | GPIO17 | CDC1 RP TX -> FPGA RX (works) |
| R7 (0 ohm) | GPIO14 | GPIO18 | CDC1 RX, dead FPGA -> RP direction |
No unused dedicated net exists; the two config nets whose post-config role is unused (GPIO3/RP2 and GPIO5/RP3) are shared with SPI config (no conflict: the firmware releases them after the load and CDC1 only claims the pin when the FPGA is configured and the port is open).
Chosen: **FPGA GPIO3 -> RP GPIO2** (CDC1 RX). Reason: proven reliable FPGA output pad, free after configuration. RP GPIO2/3 have no UART RX function (uart0 RX = GPIO1/13/17/29, uart1 RX = 5/9/21/25), so the existing PIO UART RX is used. FPGA GPIO5 -> RP GPIO3 is the selectable alternative (`-DCDC1_RX_PIN=3`).

## Changes (uncommitted)
- CMake cache option `CDC1_RX_PIN` (2 default, 3, or 14 = original FPGA GPIO18 -> RP GPIO14; anything else is a configure error) -> `BOARD_UART1_RX_PIN` (src/board.h).
- fpga/uart_echo.pins: tx1 now GPIO3. Old map kept as fpga/uart_echo_gpio18.pins (use with CDC1_RX_PIN=14). Test design fpga/uart_echo_r.v/.pins (= uart_echo_c with tx1 on GPIO3 and the fabric counter only on GPIO5 -> RP GPIO3).
- scripts/startup_bench/install.py (BOOTSEL via stage-5 `boot` or 1200-baud touch, Windows copy, usbipd re-attach).
- Builds checked: default build (-Werror), host tests pass, CDC1_RX_PIN=14 builds, CDC1_RX_PIN=7 rejected. Test image: build_r2 (`-DTEST_ID_2E8A=ON -DCOUNTER_PROBE=ON -DCP_NO_NRESET=ON`, default CDC1_RX_PIN=2).

## Results (loader SLG_RESETS=2, scripts/startup_bench/echo1.py, 64 random bytes 2 ms apart, 5.5 s after each DFU alt 1 load)
| test | loads | fabric (counter on RP GPIO3) | CDC1 echo | CDC0 echo (control) |
|---|---|---|---|---|
| uart_echo_r, 64 B | 10 | RUN 10/10 (~810000 changes) | **64/64 bytes, 10/10 loads** | 0/10 (see below) |
| uart_echo_r, 1 KB paced run | not run | | | |
Before (FPGA GPIO18 -> RP14, NOTES_gpio18.md): CDC1 0/10.

## CDC0 control: failed in this session (not understood)
In the first load of this session CDC0 returned no (or garbled) echo, in all 10 loads, although the same design echoed on CDC1 and the same fixed loader/the earlier-passing uart_echo_c image and the earlier firmware build (build_echo) also showed no CDC0 echo afterwards. Follow-up on the then-running board: at 115200 a stream of 'U' bytes (20 ms apart) echoed 30/30 and a baud sweep centred on 115200, while single 'A', 0x00, 0x0f, random bytes did not come back correctly. A data dependent fault, not caused by this change (same result with the old firmware). Not isolated.

## Board state: NOT restored (problem)
During the follow-up test (about 13:05 local) the board disappeared from USB entirely (kernel: vhci disconnect device 42, then usbipd list has no Shrike and no RPI-RP2 drive), and did not come back in 3 minutes. Without anyone at the board it cannot be recovered in software. Last firmware installed on it: build_echo (test id 2e8a:000a), NOT the original stage-5 firmware (backup/original_stage5_lite_firmware.uf2). The FPGA OTP was never touched. The 1 KB run, the CDC0 control, and the final stage-5 reinstall remain to do once the board is plugged in again.
