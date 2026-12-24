# shrike-usb-dfu

USB firmware for the Vicharak **Shrike Lite** (RP2040 + Renesas ForgeFPGA SLG47910), modelled on
[zapta/pico2-ice-usb-dfu](https://github.com/zapta/pico2-ice-usb-dfu) (MIT OR Apache-2.0; see NOTICE; synced with upstream up to debddfc). One USB device:

- **DFU** (`dfu-util`): alt 0 `Flash` stores the 46,408-byte bitstream in the RP2040's flash and configures the FPGA from it
  at every boot (upload reads it back); alt 1 `CRAM` configures the FPGA only (lost at power-off).
- **Two serial ports** bridged to FPGA pins (UART0: FPGA GPIO6 RX / GPIO4 TX, hardware uart0; UART1: FPGA GPIO17 RX / GPIO3 TX (RP GPIO15 / GPIO2), PIO UART, 8N1; CMake `-DCDC1_RX_PIN=<2|3|14>`, 14 = the old FPGA GPIO18 -> RP GPIO14 net that never drives).
  Pins stay inputs until the FPGA is configured and the host opens the port (DTR).
- 1200 baud on either port, or `picotool reboot -u -f` (vendor reset interface), restarts into BOOTSEL.
- MCU LED (GPIO4): fast blink = FPGA not configured, slow = configured, solid = DFU session, three short flashes + pause = the last download failed (until one succeeds).

The FPGA's OTP is never programmed: only the SPI configuration image goes out. No MCU clock exists for the FPGA (internal 50 MHz oscillator).
Design notes and pin tables: [DESIGN.md](DESIGN.md). USB id **1209:0001 is the pid.codes test PID**: get a real PID before releasing.

- **Shrike-Fi (ESP32-S3):** see [`shrike-fi/`](shrike-fi/README.md) (native USB DFU + CDC, or a serial loader on the CH9102 port).

## Build
`scripts/build.sh` (host unit tests, then pico-sdk 2.3.1 + TinyUSB 0.21.0 build -> `build/shrike-usb-dfu.uf2`).
CMake options: `BOOT_FALLBACK` (default ON: reset to BOOTSEL if USB does not enumerate in 5 s; turn OFF for standalone use),
`TEST_ID_2E8A` (default OFF: bench id 2e8a:000a, test only). Test FPGA designs: `scripts/build_fpga.sh` (open flow: yosys + nextpnr-himbaechel).

## Use
Install the UF2 (hold BOOT while plugging in, copy the file), then `dfu-util -d 1209:0001 -a 0 -D design.bin`.
Wrong preamble/sync/trailer or size > 46,408 fails during the download (dfu-util exit 74). A file that is too *short* is rejected at the
end, but dfu-util 0.11 prints `dfuERROR` and still exits 0 for manifest-phase errors; check the printed state or read back.
Tests: `tests/run.sh [images...]` (host), `scripts/board_test.sh` (board).

## Loading a new design without replugging (Lite and Fi)
Earlier versions started a design only on the first load after power-up; a later load (DFU alt 1 `CRAM`, or any other
loader) completed without error but the design did not run. That was the loader sequence, not the hardware. The loader
(`src/slg47910.c`, shared by both boards) now follows the Renesas ForgeFPGA Configuration Guide, section 7.1 (Figure 26),
and watches the CONFIG signal on the SPI_SO pad (FPGA GPIO6, MISO):
1. SS, SCK, MOSI low; the CONFIG pad is a plain input **without pull-up**.
2. PWR low, 20 ms, EN low, both low for 300 ms, then EN and PWR high.
3. Wait for CONFIG to go **low** (within 5 ms; it takes a few microseconds). If it does not, the load fails (the chip was not reset).
4. Wait 3 ms, SS high for 3 us, SS low.
5. Stream the image, bit-banged on plain GPIO, MSB first, SPI mode 0.
6. Clock zeros until CONFIG goes **high** (up to 10 ms; normally no extra clock is needed). If it does not, the load fails.
7. SS high, then SS/SCK/MOSI/CONFIG are released to floating inputs.

A failed load shows as a DFU error. `fpga_configure()` logs the CONFIG timing on the Fi console.
The previous SPI-peripheral sequence is still in the tree for comparison only (`-DSLG_LEGACY_LOAD`, cmake option or
build flag; PlatformIO env `shrike_fi_legacy`); it needs a power-up for every new design.
Board-tested with this firmware: Lite (RP2040, DFU alt 1) and Fi (ESP32-S3, DFU alt 1) each took three warm loads in a row
(slow blink, fast blink, slow blink) without unplugging; the FPGA LED changed as expected after every load. On the Fi the
CONFIG pin went low 1-2 us after the reset and high right after the bitstream, with no extra clocks.

## Bench status (2026-12-09)
Tested on a Shrike Lite via usbipd-win (dfu-util 0.11-dev built from source, picotool 2.3.1, both under ~/tools):
`dfu-util -a 1`/`-a 0` downloads of blink/uart_echo OK (24/24 in a stress loop), upload equals input, image survives a reboot,
wrong preamble/sync/trailer/oversize files fail with exit 74, short file reports `dfuERROR` but exits 0 (dfu-util behaviour),
CDC0 (FPGA GPIO6/GPIO4) echoes 1000 random bytes at 115200 through `fpga/uart_echo.v`, `picotool reboot -f -u` and a 1200-baud touch
both reach BOOTSEL. CDC1 receive now via FPGA GPIO3 -> RP GPIO2 (2026-12-11, NOTES_cdc1_reroute.md: 64-byte echo 10/10 loads; 1 KB run pending). Earlier: CDC1 receive from FPGA GPIO18 (retested 2026-12-11 with reliable FPGA start-up: still 0/10, and the vendor image cannot drive GPIO17/18 either; see NOTES_gpio18.md). One unexplained failed download occurred right after
a reboot (not reproduced in 24 further downloads).
Bench-only build options: `-DTEST_ID_2E8A=ON` (reuse the 2e8a:000a id that an existing usbipd bind covers), `-DPIO_LOOPBACK_TEST=ON`, `-DPIN_PROBE=ON`, `-DCOUNTER_PROBE=ON`, `-DOFF_RT=ON` (runtime FPGA power-off time: set the CDC0 baud to 10000 + ms before a load, e.g. 13000 = 3000 ms, to measure the shortest EN/PWR-low time that still gives a clean reload).
`scripts/win_install.sh` copies a UF2 to the BOOTSEL drive through Windows, so no button or admin rights are needed.

Resolved (2026-12-11): the FPGA GPIO18 -> RP GPIO14 net never drives (NOTES_gpio18.md), so CDC1 receive was rerouted to FPGA GPIO3 -> RP GPIO2
(NOTES_cdc1_reroute.md, 64-byte echo 10/10 loads); RP2040 -> FPGA GPIO17 works. The fpga/diag_* designs were used for that search.
The Shrike was left running its original shrike_rtos stage-5 firmware (`backup/original_stage5_lite_firmware.uf2`; official MicroPython
is in `backup/official_micropython_lite.uf2`).
