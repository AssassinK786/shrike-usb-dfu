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

## Quick start (native USB DFU, the default flow)
The board has two USB-C sockets: one goes to the on-board CH9102 (UART), the other (J1) is the ESP32-S3's own USB.
Plug J1 **directly into a computer port**, then:

    dfu-util -d 1209:0001 -l                    # shows alt 0 "Flash" and alt 1 "CRAM"
    dfu-util -d 1209:0001 -a 0 -D design.bin    # store the image in flash
    # unplug all USB cables for a few seconds, plug back in: the boot load starts the design
    dfu-util -d 1209:0001 -a 1 -D design.bin    # or: load the FPGA now (CRAM), see the limitation below

Images are the 46,408-byte SLG47910 bitstreams from the open flow or the vendor tools.
Alt 1 (CRAM) starts the new design at once, also when another design is already running: the loader resets the FPGA
and uses the Renesas configuration handshake (see [Loading a new design without replugging](#loading-a-new-design-without-replugging)).
Alt 0 additionally stores the image, which is loaded at every boot.

## Build and flash the firmware
    pio run -e shrike_fi            # native USB DFU firmware (default)
    pio run -e shrike_fi_ser        # serial loader firmware (fallback)

The first time (or to switch variants) flash over the CH9102 socket with esptool; afterwards DFU is all you need for designs.
`/dev/ttyACM0` is the CH9102 port (on Windows a COM port):

    esptool --chip esp32s3 --port /dev/ttyACM0 --baud 460800 write_flash 0x10000 .pio/build/shrike_fi/firmware.bin

Flash only the application at 0x10000 (the board's bootloader and partition table stay). If the board carries no
compatible bootloader/partition table, flash `.pio/build/<env>/firmware.factory.bin` at 0x0 instead.
Unplug and replug after flashing; J1 then enumerates as 1209:0001.

## Fallback: serial loader (env `shrike_fi_ser`, CH9102 socket)
Use it when native USB is not available. Flash `shrike_fi_ser` as above, then
`tools/fi_load.py [-p PORT] [--baud N] [--off MS] CMD` with `ping`, `info`, `load FILE`, `store FILE`, `boot`, `erase`.
Opening the CH9102 port can reset the ESP32 (DTR/RTS wiring); the stored image is loaded again at boot.
`tests/test_ser.sh` runs the protocol against a host simulation (`tests/ser_sim.c`).
The same loader sequence is used, so loading a new design over a running one needs no replug.

## Troubleshooting
- **No 1209:0001 device / "device descriptor request failed":** plug J1 (the native socket, not the UART one) directly
  into a laptop or desktop port. A USB-C hub tested here did not pass the native USB data; the CH9102 socket worked through it.
- **Wrong socket:** the CH9102 socket shows a serial port only; DFU needs the native one. Both have a USB-C shape.
- **WSL:** USB devices are not visible until attached with `usbipd`: `usbipd attach --wsl --busid <id>` for
  1209:0001 (DFU) and, for flashing, the CH9102 serial device. Re-attach after each replug or reset.
- **dfu-util needs permissions:** add a udev rule for 1209:0001 or run it with sudo.
- **Design downloads but does not run / DFU error on download:** the console shows `load FAILED` with the CONFIG timing.
  "never LOW" = the FPGA did not reset (check that nothing pulls the CONFIG pad, i.e. the S3's GPIO13, high); "never HIGH" =
  the bitstream was not accepted. Replug once and retry; report it if it repeats.
- **Native USB never enumerates after a custom build:** keep the ESP32-S3 USB-Serial/JTAG peripheral enabled (see above).
- **Recovery:** hold BOOT while resetting (or use the CH9102 socket with esptool) to reflash the firmware.

## Loading a new design without replugging
Earlier firmware started a design only on the first load after power-up. The cause was the load sequence. The loader now
follows the Renesas ForgeFPGA Configuration Guide, section 7.1 (Figure 26), with three details that mattered on this board:
- the load is bit-banged on plain GPIO (no SPI peripheral), MSB first;
- the CONFIG pad (SPI_SO, FPGA GPIO6 = ESP32-S3 GPIO13) is a plain input **without the internal pull-up**: with the pull-up
  on, the FPGA no longer reset on later loads;
- PWR goes low first, EN 20 ms later, both stay low for 300 ms, then the loader waits for CONFIG low, 3 ms, SS pulse 3 us,
  streams, clocks until CONFIG is high, raises SS and releases SS/SCK/MOSI/CONFIG to floating inputs.
The sequence is shared with the Shrike Lite firmware (`../src/slg47910.c`). Research build before the merge: four warm loads in a
row on a Shrike-Fi (fast, slow, fast, slow blink) all ran. The old SPI2 sequence is kept for comparison (`pio run -e shrike_fi_legacy`).
Details and measurements: `../docs/warm_reload_findings.md`.
