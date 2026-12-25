# DESIGN

USB firmware for the Vicharak **Shrike Lite** (RP2040 + Renesas ForgeFPGA SLG47910).
Same idea as zapta/pico2-ice-usb-dfu (MIT OR Apache-2.0; parts adapted, see NOTICE), different FPGA.

## Hardware facts (Vicharak docs `shrike_pinouts.md`, `hardware_overview.md`, ShrikeFlash source, MicroPython flasher)
- The FPGA has **no flash**. It is SRAM-configured over SPI by the RP2040 after every power-up (46,408-byte image).
  Its OTP NVM is never touched: the firmware sends only the image bytes, nothing else, on that bus.
- Link RP2040 GPIO -> FPGA GPIO (internal, 6-bit bus): GPIO12 PWR, GPIO13 EN (reset/power sequencing);
  GPIO2 SCK->FPGA GPIO3, GPIO1 SS->GPIO4, GPIO3 MOSI->GPIO5, GPIO0 MISO<-GPIO6. After configuration these four
  are ordinary FPGA pads. Two more nets, RP GPIO15 <-> FPGA GPIO17 and RP GPIO14 <-> FPGA GPIO18 (0-ohm links, fitted by default).
- LEDs, active high: MCU GPIO4, FPGA GPIO16.
- Clock: **no MCU clock reaches the FPGA**. It uses its internal 50 MHz oscillator (pin-file `set_io clk W0`,
  and the design must drive the oscillator-enable pad (`set_io clk_en OSC_CTRL_EN`) high). Nothing to provide.
- Done/status: **none** known (no DONE pin on the board; FPGA GPIO6 "SPI_SO/CONFIG" is not documented as status).
  So configuration success cannot be read back. We validate the image before sending and report SPI errors only.
- Flash: W25Q32 per docs (4 MB); the Arduino/PlatformIO `pico` build assumes 2 MB, so we only use the top 64 KB of the first 2 MB.

## Configuration sequence (MicroPython/ShrikeFlash timing, works on Lite; Fi needs it too)
SS,EN,PWR low 100 ms; EN,PWR high 100 ms; SS high 2 ms; SS low; stream image, SPI mode 0, 1.6 MHz; SS high; 100 ms.

## Image check (`src/slg47910.c`)
Exactly 46,408 bytes = 1280 zero preamble + sync `AA 22 FF 11` + 9 header words + 1024 rows x 11 words + 32 zero trailer
(forgefpga-flow `mcu_image.py`; all 40+ vendor/open images surveyed fit). The 9 header words vary per design (7 variants seen)
and are not whitelisted.

## USB device
VID:PID **1209:0001** (pid.codes test PID, NOT for release: get a real PID). Interfaces: 0-1 CDC "FPGA UART0", 2-3 CDC "FPGA UART1",
4 DFU. DFU alt 0 "Flash" (store in RP2040 flash and configure at every boot; upload returns the stored image),
alt 1 "CRAM" (configure only). Both buffer the whole 46,408 bytes in RAM; commit happens in the callback of the last byte, so
size/header errors surface as DFU errors (`errFILE`, `errWRITE/ERASE/VERIFY`, `errFIRMWARE`).
Short file: only detectable at manifest (`errFILE`, nothing stored/loaded). dfu-util 0.11 (read `dfu_load.c`) does NOT fail on a manifest-phase
error: it prints `state(10) = dfuERROR` and exits 0. Wrong header / oversize / bad trailer / flash errors fail during DNLOAD and give a non-zero exit.

## Serial ports (8N1 only on port 1; all gated: pins are inputs until the FPGA is configured AND the host opened the port, DTR)
| CDC | RP2040 | FPGA | Engine |
|---|---|---|---|
| 0 | GPIO0 TX, GPIO1 RX | GPIO6 RX in, GPIO4 TX out | hardware uart0 (also config MISO/SS: only used after config) |
| 1 | GPIO15 TX, GPIO2 RX (default; `-DCDC1_RX_PIN=2/3/14`) | GPIO17 RX in, GPIO3 TX out (GPIO18 -> RP GPIO14 never drives) | PIO UART (neither pin has a UART RX function) |
1200 baud on either port -> BOOTSEL.

## Storage (`src/store.*`)
Top 64 KB of 2 MB: sector 0 = header {magic, length, CRC32}, sectors 1-12 = image. Write order: erase header, erase/program image,
read-verify, header last. Boot: configure only if header+CRC valid. Interrupts off only per erase/program op.

## LED (GPIO4)
Fast blink: FPGA not configured. Slow blink: configured. Solid: DFU session active.

## Layers / Shrike-Fi (ESP32-S3, later, not implemented)
`slg47910.c` + `dfu_core.c` + `store.c` (format, CRC) have no SDK includes and are host-tested. Everything board-specific is `port_rp2040.c`,
`store_rp2040.c`, `uart_bridge.c`, `board.h`. A Fi port supplies a `slg_port_t` (EN9 PWR8 SS10 SCK12 MOSI11 MISO13; needs the same
timing, not ShrikeFlash's 500 ms SS-low) and a storage backend (LittleFS/NVS); USB there is native ESP32-S3 TinyUSB.

## Bench results (Shrike Lite, 2026-12-09; details in README)
Works on silicon: USB enumeration, DFU alt 0/1 download + readback (cmp equal), persistence across reboot, bad-file rejection,
CDC0 echo through the FPGA (1000 bytes), 1200-baud and picotool vendor-interface reset to BOOTSEL, PIO UART TX/RX in internal loopback,
RP2040 GPIO15 -> FPGA GPIO17 (PIO TX path). **Open:** FPGA GPIO18 -> RP2040 GPIO14 shows no signal (probe: 0 edges), so CDC1 receive
from the FPGA is unproven; pad/flow issue not isolated (diag_out.v is the next experiment).
Update 2026-12-11 (NOTES_gpio18.md): retested with reliable start-up and confirmed-running fabric: CDC1 echo 0/10, FPGA GPIO17/18 never drive; the vendor gpio_extender_14pin image does not drive them either (it drives GPIO0-15), so this is not an open-flow pad bug. CDC1 receive was therefore moved to FPGA GPIO3 -> RP GPIO2 (the post-config-free SPI SCK net): 64-byte echo 10/10 loads on the board (NOTES_cdc1_reroute.md; 1 KB run and CDC0 control still open). `CDC1_RX_PIN=14` selects the old pin.
PCB netlist (R7: F_GPIO18-GPIO14,
R8: F_GPIO17-GPIO15, both fitted) agrees with the docs table.

## Recovery without buttons
Reset interface (picotool reboot -f -u), 1200-baud touch on either CDC port, and `BOOT_FALLBACK` (watchdog: if USB has not enumerated in
5 s the next boot goes to BOOTSEL; turn OFF for standalone use). Store region 0x100000-0x10FFFF is clear of the firmware (<64 KB) and of the
Arduino-Pico LittleFS at the top of a 2 MB part; MicroPython's filesystem would overlap it.

## Upstream sync (zapta/pico2-ice-usb-dfu up to debddfc, 2026-12-11)
Base of this port: upstream 416b45e (initial). Applied: CI actions checkout/upload-artifact v7 (7b7a135). Already present independently:
tusb_init root port and literal DFU alt count (7adba51). Adapted: failed-download indication on the single MCU LED (e329bd3; three short
flashes + pause until a download completes). Not applicable: flash CS timing (b4f5b3a; store uses the SDK flash routines, no bit-banged CS),
12 MHz clock/CDONE (ad8df34), USB interface order/names/manufacturer (c839fda, 454e761, 5038497; we keep 1209:0001, CDC0 = UART0, CDC1 = UART1),
Logix examples, README text (b33f8e2, 1ec0706, debddfc).
