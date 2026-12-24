# Shrike-Fi (ESP32-S3) target

ESP32-S3 port of this project for the Vicharak **Shrike-Fi** board (ESP32-S3 + Renesas SLG47910 ForgeFPGA).
It shares the FPGA loader, DFU core and flash store with the RP2040 (Shrike Lite) firmware through `src/shared/`
(symlinks to `../src`). Built with PlatformIO / ESP-IDF; unofficial, not affiliated with Vicharak or Renesas.

Two firmware variants (PlatformIO envs):

| env | interface | what |
|---|---|---|
| `shrike_fi` | **native USB** (the USB-C socket marked power) | TinyUSB device 1209:0001 (pid.codes test PID): DFU alt 0 `Flash` (stored image, loaded at every boot), alt 1 `CRAM` (load the FPGA now), plus 2 CDC ports bridged to FPGA pins |
| `shrike_fi_ser` | **UART0 via the on-board CH9102** (the USB-C socket marked UART) | small framed serial protocol, host tool `tools/fi_load.py` |

Both keep the ESP32-S3 USB-Serial/JTAG peripheral enabled (IDF default). Disabling it makes the native socket fail
to enumerate ("device descriptor request failed").

## Build and flash
    pio run -e shrike_fi            # or -e shrike_fi_ser
    esptool --chip esp32s3 --port /dev/ttyACM0 --baud 460800 write_flash 0x10000 .pio/build/shrike_fi/firmware.bin
Flash only the application at 0x10000 (the board's bootloader and partition table stay); `/dev/ttyACM0` is the CH9102 port.

## Use (DFU, env `shrike_fi`)
    dfu-util -d 1209:0001 -a 1 -D design.bin   # load the FPGA now (CRAM)
    dfu-util -d 1209:0001 -a 0 -D design.bin   # store; loaded at every power-up
Images are the 46,408-byte SLG47910 bitstreams from the open flow or the vendor tools.

## Use (serial, env `shrike_fi_ser`)
`tools/fi_load.py [-p PORT] [--baud N] [--off MS] CMD` with `ping`, `info`, `load FILE`, `store FILE`, `boot`, `erase`.
Opening the CH9102 port resets the ESP32 (DTR/RTS wiring); the stored image is loaded again at boot.
`tests/test_ser.sh` runs the protocol against a host simulation (`tests/ser_sim.c`).

## Known limitation: one FPGA load per power-up (same on the Shrike Lite)
The SLG47910 starts a design only on the **first** configuration after power-up. Later configurations while the board
stays powered complete without error (DFU CRAM, the serial loader, a bit-banged stream, or an ESP32 restart with its
boot load), but the new design does not run. This was checked with designs clocked from the internal oscillator and
from the board's 50 MHz oscillator (`fpga/blink_ext.v`, X1 on FPGA GPIO2; it blinks after a cold start).
The board cannot switch the FPGA supplies from firmware (core LDO enable tied to its input, VDDIO on 3V3; ESP GPIO8/9
only reach the FPGA's EN/PWR pins), and holding EN/PWR low does not clear it. Only removing USB power does.

**How to change the design:** store it with DFU alt 0 (or `fi_load.py store`), unplug both USB cables for a few seconds,
plug back in; the boot load starts it. Question to the board maker: vicharak-in/shrike#144.

## Pins (from the board schematic)
FPGA EN = ESP GPIO8/9 (EN and PWR, driven together), config SPI SS 10, SCK 12, MOSI 11, MISO 13, FPGA LED = FPGA GPIO16,
ESP status LED = GPIO21, native USB = GPIO19/20.

Licence: as the rest of the repository (Apache-2.0 OR MIT), see `NOTICE`.
