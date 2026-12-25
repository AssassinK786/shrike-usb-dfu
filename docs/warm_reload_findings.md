# SLG47910 second load without power removal ("warm reload") — datasheet and schematic findings

Status: research notes, 2026-12-24. Nothing here was run on a board. Question to the board maker is still open
(vicharak-in/shrike#144).

## Problem
On Shrike Lite (RP2040) and Shrike-Fi (ESP32-S3) the SLG47910 starts reliably only after a USB power-up. A second
configuration over the Vicharak sequence (SS/EN/PWR low 100 ms, EN/PWR high 100 ms, SS high 2 ms then low, stream SPI
mode 0 at 1 MHz, SS high) is accepted, but the design does not run (LED steady). Long off times, two cycles, Hi-Z pins,
pin order, extra clocks and an external-clock design were all tried without effect; only removing USB power recovers it.

## Sources
- SLG47910 Datasheet R19DS0120EU0106 Rev 1.06 (Renesas): sec. 1.2.5, 1.2.8 + Table 1, Table 5, sec. 2.4.2/Table 6,
  sec. 3.3.5 (POR), 3.3.10, sec. 7 (Figures 16-18, Table 11), sec. 8.1, sec. 10 register map (bits 192-193, 210, 215-217).
- ForgeFPGA Configuration Guide R19US0005EU0251 Rev 2.51, sec. 7.1 "MCU Configuration in SLG47910" (p. 29, Figure 26), sec. 4.2, sec. 3.3.
- Shrike hardware repo (vicharak-in/shrike): `hardware/shrike-lite/kicad/v1_r0.5` and `hardware/shrike-fi/kicad/v1_r0.3` schematics.
Not reviewed: ForgeFPGA Evaluation Board R2.0 User Manual (datasheet ref. [5]).

## What EN and PWR are (datasheet)
- PWR = nRST, EN = nSLEEP, both active-low inputs, **not** supply pins (sec. 1.2.8, Table 1, Table 5).
- PWR=0 (EN any): Reset/Off state: core configuration not retained, core power-gated, PLL/OSC/OTP off, GPIO Hi-Z
  (unless REG_GPIO_KEEP), BRAM lost (unless REG_BRAM_KEEP).
- PWR=1, EN=0: retention/low-power: configuration and BRAM retained, GPIO retained.
- PWR=1, EN=1: configuration / functional mode.
- Timing (sec. 3.3.10): PWR must be low >= 500 us (TnRST_ENT); PWR rise -> start of configuration 215 us typ / 310 us max (TnRST_EX);
  EN low >= 500 us for retention; EN rise -> functional 149/225 us.
- Reset takes effect only after user clocks stop (two falling edges or 5 us) (sec. 7, after Figure 17).
- "PWR and EN modes are supported only in functional and configuration states and are not supported in the
  Read/Programming state" (sec. 7, below Figure 18).
- Figure 16 note 3: "The nRST = 0 setting can only take effect when the 'Chip Reset source' register is set to 0 and the
  device is set to only configure from the internal OTP." Register bit 216 (Chip Reset source, default 0): 0 = PWR pin
  resets, 1 = INT_FPGA_RESET IOB resets. This note can be read as "PWR does not reset an SPI/MCU-configured device"; it is
  not explained further. If true, no PWR/EN sequence can fix the warm reload.
- POR (sec. 1.2.5, 3.3.5): a POR happens when VDDC or VDDIO drop below the power-off thresholds
  (VDDC 0.33..0.95 V, typ 0.69 V; VDDIO 0.91..1.29 V, typ 1.11 V); supplies must ramp 0.3..10 ms; POR delay about 1-2 ms.
  So a true reset by supply needs the rails to actually fall below those levels; this is what a USB replug does.
- No errata section in the datasheet (Rev 1.06); no reset pin other than PWR; no SPI command for soft reset or
  "clear configuration" is documented. After OTP write, "POR (or PWR pin LOW)" disables MCU/OTP-write/OTP-read (Config Guide sec. 4.2),
  and "to change the bitstream, reset the chip via the nRST pin" (SPI-flash boot-control text, p. 16): Renesas describes nRST as the re-configuration mechanism.

## Documented MCU (SPI target) configuration sequence (Config Guide sec. 7.1, Figure 26)
1. Power on; SPI_CS (GPIO4) = 0, nRST (PWR) = 1, nSLEEP (EN) = 1. (SS must be LOW when configuration starts, else the
   chip becomes SPI master and drives SCLK on GPIO3 to read an external flash; datasheet sec. 7 and 8.1.)
2. Wait 3 ms. 3. SPI_CS = 1. 4. Wait 3 us (TS_SSN_H typ 3 us between signature word and bitstream). 5. SPI_CS = 0.
   Send the bitstream with SS low, SI = 0 for the padding, mode 0, <= 16 MHz.
6. After POR the CONFIG signal on SPI_SO (GPIO6) goes LOW = ready; keep clocking (postamble) until CONFIG goes HIGH, then
   set SPI_CS = 1 **when CONFIG is HIGH**.
7. Switch the SPI pins (GPIO3-6) to Hi-Z **within 10 us** after the SS rising edge (they become user GPIO).
Differences from the Vicharak flash(): it does not look at CONFIG (GPIO6), uses a 2 ms SS pulse and a 100 ms wait instead of 3 ms/3 us, and leaves
the SPI pins driven or at a fixed end state. All of those are harmless cold; none were tried with the CONFIG handshake warm.

## Power topology (schematics)
Shrike Lite r0.5 (Power and FPGA sheets): USB-C VBUS -> AP2112K-3.3 LDO (EN tied to VIN) -> 3.3 V for RP2040 **and** SLG47910 VDDIO;
VBUS -> SL6206-ADJ LDO (EN tied to VIN) -> 1.1 V for RP2040 core **and** SLG47910 VDDC. Only 100 nF per FPGA rail locally.
RP2040 GPIO12 -> FPGA PWR (pin 11), GPIO13 -> FPGA EN (pin 10), directly. No load switch, no enable line from any GPIO.
The FPGA supply cannot be switched by software; the schematic itself carries the Table 1 reset/retention table next to the EN/PWR note.

Shrike-Fi r0.3: USB-C and optional Li-ion through a TPS2113A power mux (MUX_OUT) -> SL6206 1.1 V LDO (EN tied to VIN) and XC6220 3.3 V LDO
(EN tied to VIN, power-tree sheet: FPGA from both). ESP32-S3 GPIO9 -> FPGA EN (pin 10), GPIO8 -> FPGA PWR (pin 11) as drawn; the schematic note box says the
opposite ("PWR on GPIO9, EN on GPIO8"), the drawing, docs and firmware use EN=9, PWR=8. A 50 MHz oscillator drives FPGA GPIO2. Again no
switchable supply. Removing power needs USB (and battery) removal.

Conclusion: on both boards EN/PWR are the only MCU-controlled reset handles; there is no pin and duration that removes FPGA power.

## Is a software fix possible? Unknown; one untried documented sequence
Two hypotheses remain open:
- H1: the device resets correctly on PWR low but the Vicharak sequence does not follow the documented handshake (CONFIG wait, postamble, Hi-Z within 10 us), and a
  second load only appears to succeed.
- H2: PWR low does not reset a device that was configured over SPI (Figure 16 note 3, "not supported in the Read/Programming state").
  Then it is a silicon/board limitation; the fix is a board change (supply switch).
Not yet checked: register bits 192/193/216 as shipped in the Vicharak bitstreams (their .bin layout is not the plain Go Configure MCU layout, so bit positions were not decoded).

### Next board test (no hardware changes), per warm load
0. Pins as inputs with the old design running. Add logging of GPIO6 (CONFIG/MISO) level.
1. SS=0 (drive), SCK=0, MOSI=0. EN=1, **PWR=0 for 100 ms** (variant: EN also 0).
2. PWR=1. Poll GPIO6 for 5 ms: **does it go LOW within ~1 ms?** (datasheet: CONFIG LOW after reset). Record timestamp. If it never goes LOW: PWR did not reset the chip (H2) -> stop, this is the answer.
3. Wait 3 ms. SS=1, 3 us, SS=0. Send the bitstream mode 0, 1 MHz (<= 16 MHz), MOSI 0 in padding. Then clock zeros one at a time, checking GPIO6, until it reads HIGH (timeout ~10 ms; log the number of extra clocks and the timeout).
4. SS=1 when GPIO6 is HIGH; within 10 us make GPIO3-6 inputs (Hi-Z) with no pull. Compare also the "driven low end state" variant, which is what worked cold.
5. Outcomes to record: did GPIO6 go LOW after PWR release, did it go HIGH after the stream, LED result. Repeat three times; do a cold replug between series.
Variants: PWR-only low vs EN+PWR low; wait 3 ms vs 100 ms between PWR high and the SS pulse; PWR low 1 s.

### If H2 holds (hardware route, for Vicharak)
Give the FPGA rails a switch: one GPIO-controlled load switch or LDO enable for both VDDC and VDDIO (or for the 1.1 V LDO
SL6206 EN pin plus a pull-down to discharge it), with off time long enough to bring VDDC under ~0.3 V (datasheet off threshold 0.33 V minimum) and VDDIO under 0.9 V.
On the existing Lite the SL6206 EN pin (U2 pin 3) is tied to VIN; cutting that and driving it from a GPIO would reset only VDDC; not verified and not recommended without the above test.

## Open
- Reply from Vicharak (#144).
- Evaluation Board R2.0 manual: whether the Renesas board uses a supply switch to re-emulate.

## Board test attempt 2026-12-24 (Lite) — NOT completed
RAM test program built (tests/lite_reset_handshake: cold load with GPIO0 logging, then warm variants A/B/C with MISO pull-up off/on, documented
Fig. 26 handshake, results over USB CDC; host.py drives it). No result: every BOOTSEL/RAM-run step makes the device leave WSL (usbipd) and each
re-enumeration needs a manual reattach; after the RAM image was started and the device was reattached, the board showed up as the flash firmware
again, so the test never ran. H1 vs H2 still undecided. Next time: run with the device attached persistently (usbipd auto-attach) or with
the user at the keyboard for the two reattaches (BOOTSEL, RAM firmware).

### Update 2026-12-24 (second attempt): why the RAM image never answered
Root cause of the failed run: the test image was built without TinyUSB (the SDK `lib/tinyusb` submodule is not initialised; CMake only warns, map file had
0 tusb symbols). The RAM image started fine (picotool load -x succeeded, BOOTSEL left the bus) but has no USB at all, so the board vanishes from
the host and the program waits forever for the 'g' byte; no CDC, no 1200-baud touch, no `picotool reboot` possible. The earlier "came back as flash
firmware" was a replug. Fix: configure with `-DPICO_TINYUSB_PATH=<tinyusb checkout>` (as the PR #159 loader build does) and check `grep -c tusb *.elf.map` > 0
before loading. Everything else (no_flash binary type, entry 0x20000000, bitstream slot inside the image, 98 KB image) was correct.
Status of the handshake test: not run in this attempt (board was left running the USB-less image and needs a power cycle before the rebuilt image can be loaded).
Side note from the PR loader: its flash path uses TWO PWR/EN power cycles before the SS pulse; the handshake test only tries one.

## Board test 2026-12-24 (Lite, third attempt) — RESULT: H1 (warm reload works with the documented handshake)
RAM image with TinyUSB (tusb symbols present), enumerated as CDC; full log captured. Variants: A = PWR low 100 ms; B = EN+PWR low 100 ms;
C = PWR low 1 s; D = EN+PWR low 100 ms, high, low again 100 ms (two cycles as in the PR #159 loader). Each followed by the Fig. 26 handshake
(SS=0 during reset, 3 ms wait, SS pulse 3 us, bitstream mode 0 ~500 kHz, extra clocks until CONFIG high, SS=1, pins to Hi-Z). Pull-up off (0) / on (1) on GPIO0 while polling.

| variant | GPIO0 before reset (design running) | GPIO0 during PWR low | LOW after PWR rise | after stream | extra clocks |
|---|---|---|---|---|---|
| cold (reference) | 0 (not yet configured) | 0 | 0 us | HIGH | 0 |
| A0 / A1 | 1 | 0 | 1 us / 214 us | HIGH | 0 / 0 |
| B0 / B1 | 1 | 0 | 1 us / 214 us | HIGH | 0 / 0 |
| C0 / C1 | 1 | 0 | 1 us / 214 us | HIGH | 0 / 0 |
| D0 / D1 | 1 | 0 | 1 us / 215 us | HIGH | 0 / 0 |

GPIO0 (CONFIG) is 1 with the design running, drops to 0 as soon as PWR goes low (the chip is reset, user outputs released), stays LOW after PWR rise
(including with the pull-up on, so it is driven), and goes HIGH immediately after the bitstream, i.e. exactly the cold-load handshake, in every variant.
No variant showed "never LOW", so H2 (PWR does not reset an SPI-configured device) is not supported.
LED look (after D1, 2 s+ after the warm load): the FPGA LED and the RP2040 LED both blink (user report) = PASS. Caveat: the bitstream is the same one that was
loaded cold, so blinking alone cannot prove a fresh configuration; the GPIO0 drop/LOW/HIGH sequence is the evidence that it reconfigured.
Conclusion: H1. Warm reload works on the Lite with the documented sequence: SS low, EN/PWR low (100 ms, optionally two cycles), wait for CONFIG LOW, 3 ms, SS pulse, stream,
clock until CONFIG HIGH, SS high, SPI pins Hi-Z. A, B, C and D all pass the handshake; not separated is which minimal variant is needed (all pass), so the simplest (A) is enough for the handshake.
Not tested: a different bitstream warm (functional proof of a changed design); worth doing next with a design that differs visibly.

## Functional proof attempt 2026-12-24 (Lite, fast-blink warm load) — NOT completed
Design 2 built with the open forgefpga-flow: `fpga/blink_fast.v` (copy of blink, toggle compare 50_000_000 -> 8_333_333, ~6x faster, expected ~4 Hz; same pins),
`fpga/build/blink_fast/bitstream_spi.bin` (46408 bytes, differs from blink at byte 1412). RAM image `tests/lite_reset_handshake/main_proof.c` (two bitstream slots,
cold bs1 -> 8 s -> warm bs2 with variant A + handshake), built in build3 with TinyUSB (77 tusb symbols in the map).
Result: the image enumerates and starts, but in three runs (65 KB slots, 48 KB slots, with and without progress prints) the program stops answering
over CDC during the cold bitstream clock-out (last line "stream begin" / "bb 16384"), so the warm step was never reached and no LED check was asked.
The known-good single-slot image (`lite_hs_patched2.bin`) run on the same board in the same session passed the cold load and variant A as before,
so the board is fine; the cause is in the new image (not found; candidates: the extra prints/sleep around the stream, the second slot, or the image layout).
Next: derive the proof from the working main.c with minimal changes (second slot only, no extra prints), then compare.
The board was returned to the GizmoBSD firmware (`picotool reboot -f`, console re-enumerated). Flash was never written.

## Functional proof 2026-12-24 (Lite, simple method) — warm-loaded blink_fast
Method: unchanged working single-slot image, only the bitstream differs: `lite_hs_fast.bin` = build2 `lite_hs.bin` patched (same `patch()` as patch_run.py) with blink_fast
(patched2 reproduced byte-exact from the blink bitstream; `cmp -l` shows 3187 differing bytes, all inside the bitstream slot). Run 1: blink image (cold + A-D) leaves the slow blink running.
Run 2, without unplugging: `picotool reboot -u -f`, load fast image. Handshake data identical to the third attempt: before each warm reset GPIO0=1, during PWR low 0, LOW after PWR rise (1 us pu off / 213 us pu on), HIGH after the stream, 0 extra clocks, A0-D1 all pass.
Observation: at the start of run 2 GPIO0 read 0 (not 1), i.e. the RP2040 reboot to BOOTSEL/RAM image already dropped CONFIG (FPGA reset or released); so the "cold" step of run 2 was a real cold load of the fast design and A-D were warm reloads over a running FAST design, not over the slow one.
LED: user saw one LED blinking fast and one slow (labels disputed: the LED near the power LED is the MCU LED, the FPGA LED is GPIO16 near RST). The RAM image holds the MCU LED steady, so the fast LED is
the FPGA's blink_fast (~4 Hz) = the changed design is running after the warm reload sequence. Not separated: warm change of design without an intervening reset-by-reboot.
Board returned to GizmoBSD (`picotool reboot -f`), console enumerates. Flash never written.

## Definitive warm design-swap proof 2026-12-24 (Lite) — PASS
One RAM program run, FPGA supply never removed, no RP2040 reboot between the two loads (`tests/lite_reset_handshake/main4.c`, `host4.py`, built with TinyUSB, 77 tusb symbols).
Sequence: cold load of the slow blink (embedded slot, handshake: CONFIG LOW at 0 us, HIGH after stream, 0 extra clocks) -> MCU LED (GPIO4) held steady on -> look 1 -> host sends the fast
bitstream over USB CDC into a RAM buffer (`B` + len + data + CRC32; 46408 bytes, CRC OK, no prints during the transfer) -> variant A (PWR low 100 ms, SS low during reset, CONFIG LOW within 0 us of PWR rise,
3 ms, SS pulse 3 us, stream, 0 extra clocks, CONFIG HIGH, pins released) -> look 2.
GPIO0: 1 just before the variant-A reset (slow design running), 0 during PWR low, 0 after PWR rise, 1 after stream, still 1 three seconds later.
LED look 1: MCU LED steady, FPGA LED blinking slowly. LED look 2 (same run): FPGA LED blinking fast, MCU LED steady = PASS. The changed design runs after a warm reset by the program's own PWR pulse
plus the documented handshake (H1 confirmed functionally).
Physical LEDs per the user's photo: RST is the upper button (next to the crystal), BOOT the lower button (near USB); the earlier "LED near BOOT/RST" wording was swapped by the user. The FPGA LED (GPIO16) and the MCU LED (GPIO4) were identified by behaviour; the user reported the red LED near USB/BOOT lit steady (MCU).
Board returned to GizmoBSD with `picotool reboot -f`; flash never written.

## Shrike-Fi warm-reload test with the Fig. 26 handshake 2026-12-24 — PARTIAL: first warm load passes, every later one fails
Build: Fi-only option `-DFI_HANDSHAKE=1` (env `shrike_fi_hs`, `shrike-fi/src/port_esp32s3.c`, shared loader untouched). Before each CRAM load: SS/SCK/MOSI low, EN+PWR (S3 GPIO9/8) low 100 ms, high,
poll CONFIG = MISO (FPGA GPIO6 = S3 GPIO13) for LOW, 3 ms, SS pulse 3 us, stream 1.6 MHz mode 0, clock single bytes until CONFIG HIGH (10 ms limit), SS high, SS/SCK/MOSI/MISO to Hi-Z. FPGA LED = FPGA GPIO16 (D12) as on the Lite, so the Lite bitstreams blink/blink_fast were used unchanged.
Console (UART0) per load: MISO before reset=1 (design running), during PWR low=0, LOW 1 us after PWR rise, pre-stream 0.
| load | result | CONFIG after stream | LED |
|---|---|---|---|
| boot load of the stored design after flashing | OK | HIGH, 0 extra clocks | (not asked) |
| #1 DFU alt1 slow blink (warm over stored) | OK | HIGH, 0 extra | FPGA LED slow = PASS |
| #2 DFU alt1 fast blink (no unplug) | DFU error | stays LOW, 1088 extra clocks (10 ms timeout), HIGH only after SS rises | FPGA LED steady, ESP LED fast = FAIL |
| retries slow (x3 after #2) | DFU error | same, LOW after stream | stuck until power removal |
| after full replug: boot load OK, then DFU fast (#A) | OK | HIGH, 0 extra | FPGA LED fast (stored design was also fast, so not distinguishing) |
| #B slow after #A (no unplug), twice | DFU error | LOW after stream, timeout | not shown to user |
Pattern (2 series): the first handshake CRAM load after a boot load works, the next one fails at the same place: reset and CONFIG-LOW phases identical, but the chip does not report CONFIG HIGH after a complete stream.
On the Lite the same handshake worked repeatedly, so the difference is in the Fi firmware state on later loads (suspect: uart_bridge_link(true) after a successful load leaves the config pads routed to UART/GPIO matrix, or SPI2 re-init), not the handshake itself. Not isolated (time limit).
The first warm load, with the Fig. 26 handshake, does take (CONFIG LOW at 1 us, HIGH after stream), the first time on the Fi that a warm load over a running design worked from the DFU path with a visible change.
App flashed (app only at 0x10000): shrike_fi_hs firmware.bin md5 a8f29d850c31a140635fb01d7ab4f54c (280336 B). Open: skip uart_bridge_link around the handshake, log GPIO13 routing before a failing load.

## Shrike-Fi warm-reload fix test 2026-12-24 (pure GPIO bit-bang load, bridge off)
Change (`shrike-fi/src/port_esp32s3.c`, FI_HANDSHAKE path only; backup `.pre_bo`): the handshake load no longer uses the SPI2 peripheral. SS/SCK/MOSI = gpio_reset_pin + plain GPIO outputs (low), MISO (S3 GPIO13) = gpio_reset_pin + plain input;
stream bit-banged MSB first ~1 MHz (like the Lite test), extra clocks bit-banged until CONFIG HIGH; after the load SS high, then SS/SCK/MOSI/MISO reset and released as floating inputs. `uart_bridge_link(false)` stays in force for the whole load.
Reset order: PWR low, 20 ms, EN low, 300 ms low (was EN+PWR together, 100 ms). Each load logs func_out_sel / IO_MUX / enable / level of pins 8-13 (entry, pre-reset, post-stream).
Pin dumps: entry vs pre-reset vs post-stream identical for load 1 and later loads (pins 10-12 out_sel 0x500 / input at entry, 0x100 driven at pre-reset; pin 13 out_sel 0x500 input); the UART1/UART2 RX in-select changes 0x3c -> 0xb8 after the first USB-bridge link, harmless (released before each load). No register difference between a passing and a later load was found.
Important side result: the MISO pull-up. With the internal pull-up ON on GPIO13 during the reset, once the FPGA was in the "stuck" state (after load #2 of the first attempt) CONFIG never went LOW after PWR rise (read 1 for 5 ms), the stream then went in with no reset and the FPGA LED stayed steady (FAIL even though CONFIG read HIGH after the stream; the handshake HIGH was meaningless because the pad was pulled up). Suspect: the pull-up back-feeds the FPGA through GPIO6 while PWR is low, so the FPGA never fully resets. With the pad floating (no pull) every load saw CONFIG 0 during PWR low, LOW 1-2 us after PWR rise, HIGH right after the stream, 0 extra clocks.
Results (after a full replug, pad floating, PWR low 300 ms, bit-bang): boot load OK; warm loads fast, slow, fast (three more, no unplug), plus one more slow: all CONFIG LOW at 1-2 us, HIGH after stream, 0 extra clocks, total 664 ms.
LED looks: after the 4th warm load (fast): FPGA LED blinking fast, ESP32 LED blinking = PASS. After the 5th (slow): NOT answered by the user within the time limit (handshake passed, LED look #2 missing).
Caveat: the earlier failing variant (SPI2 peripheral, no pull-up, EN+PWR together 100 ms) failed with "CONFIG LOW after stream"; this test changed three things at once (bit-bang, PWR/EN order and 300 ms, pad floating while PWR low), so which one cures it is not separated.
App flashed (app only at 0x10000): shrike_fi_hs firmware.bin md5 81f2d450da5ba2cb8f7d065cee442a6b (245856 B).

2026-12-24 ~19:10: missing look after warm #4 (slow): user "fpga led is blinking slowly" = PASS. Fi warm series after replug (bit-bang, floating CONFIG pad, PWR-then-EN 300 ms): fast -> slow -> fast -> slow all confirmed/handshake-clean.

## Board test of the shared loader 2026-12-24 (Fi and Lite) — PASS on both
Firmware under test: the merged shared loader (src/slg47910.c, Fig. 26 sequence, CONFIG watch, no pull-up, 300 ms reset, bit-bang stream).
**Fi** (app only at 0x10000 over the CH9102, md5 dbfbf200637da07da3a19f8025d79205, esptool --after no-reset, hash verified; bootloader/partitions untouched):
| load | console | DFU | LED |
|---|---|---|---|
| boot load of stored design (alt0 = fast) | CONFIG LOW after 1 us, extra clocks 0, CONFIG HIGH | - | not asked |
| warm SLOW (alt1) | LOW after 2 us, 0 extra, HIGH | OK | FPGA LED slow = PASS ("fpga led blinking slowly, esp32 led blinking") |
| warm FAST (alt1, no unplug) | LOW after 2 us, 0 extra, HIGH | OK | FPGA LED fast = PASS |
| warm SLOW (log only) | LOW after 2 us, 0 extra, HIGH | OK | not asked |
Four loads in a row without a replug, no failure (the old SPI2 variant failed on the 2nd).
**Lite** (backup .bin preL1b did not match the device — GizmoBSD had written to its filesystem since — so a fresh `picotool save -a` was taken and verified:
~/ext/gizmobsd-shrike-backup/2026-12-24-pre_nl/lite_full_4MB_pre_nl.bin md5 9e25da5c69b739817fbeb2b99931783c). DFU uf2 md5 f825877b4a712e563ac76a4fd5c34a5c loaded with `picotool load -v -x` (verify OK).
Loads via `dfu-util -S <lite-serial> -a 1` (the Fi was also attached, both 1209:0001): SLOW OK -> FPGA LED slow PASS; FAST OK -> FPGA LED fast PASS; SLOW OK (log only). Lite has no console timing line.
Restore: 1200-baud touch on CDC0 gave BOOTSEL (`picotool reboot -f -u` does NOT work on the DFU image, id 1209:0001 is not seen by picotool); first `picotool load` attempt aborted with a picoboot connection_error
(the device re-enumerated), second `load -v` and `verify` of the pre_nl image OK; reboot; GizmoBSD console (2e8a:000a) re-enumerated after re-attach. Flash alt0 was never written on either board.

## PR #159 loader board test 2026-12-24 (Lite, RAM only) — PASS
Loader: `utils/rp2040_fpga_loader` (branch utils-rp2040-fpga-loader, uncommitted bit-banged Renesas CONFIG handshake, SS/SCK/MOSI low, PWR low 20 ms, EN low, 300 ms, EN+PWR high, wait CONFIG low, 3 ms, SS pulse, stream ~300 kHz, clock until CONFIG high). Built out of tree (`cmake -B <scratch>/b159 -DPICO_SDK_PATH=~/tools/pico/pico-sdk -DPICO_TINYUSB_PATH=~/tools/pico/tinyusb`); tracked files untouched. RAM image md5 7416517b5d96d13d12cdbaba83022478 (77 tusb symbols).
Method: `shrike_lite_load.py <bitstream> --loader ... ` twice in one session, FPGA never power-cycled: `picotool reboot -u -f` + `picotool load -x -t bin ... -o 0x20000000` (no_flash image, flash never written). The script patches the bitstream slot, so the second run is a warm reload of a different design over a running one (RP2040 reboots, FPGA stays powered; the loader does its own PWR/EN reset + handshake).
- Look 1: blink (md5 bec8497849eb3a59801327bc36980e34): FPGA LED slow, MCU LED slow 0.5 Hz (= load OK) — PASS.
- Look 2: blink_fast (md5 5719bdf986b568fd14738e14a53a705c), no unplug: FPGA LED FAST, MCU LED slow — PASS (warm design swap works).
Pitfall repeated: a first attempt built without TinyUSB (submodule not initialised, 0 tusb symbols in the map) left the board without USB; its look is discarded. Check `grep -c tusb *.map` > 0.
Loader CDC text ("configured FPGA with N bytes") was not captured: it is printed once right after boot, before the host re-enumerates and opens the port; CONFIG timing was not measured in this test (see the earlier handshake logs above).
Board returned with `picotool reboot -f`; GizmoBSD console enumerates again (flash never written; verify not needed).

## BRAM after warm reload: EN low vs EN high (Lite, 2026-12-25) — NOT reproduced
Question (KargJonas, logix-ide #356): after a warm reload with PWR and EN both pulled low, logic runs but BRAM reads 0;
his fix keeps EN high during reset and pulls only PWR low (his loader's `reset()`: CS low, EN high, PWR low). Read for the
idea only; nothing borrowed (the licence of that repo could not be confirmed through the API), the test code is our own.

Setup: Shrike Lite, RAM-only test firmware `tests/lite_reset_handshake/src5/main5.c` (+ `host5.py`), flash never written,
GizmoBSD flash untouched (picotool reboot -f -u, load -x into RAM, picotool reboot -f back; GizmoBSD console enumerated again).
Reload mode C = current `slg47910.c` (PWR low, 20 ms later EN low, 300 ms, both high, Fig. 26 handshake);
mode K = same, EN kept high, only PWR low (20 ms + 300 ms).
Designs (`fpga/`, built with the forgefpga flow, native engine): `blink_fast` (plain, LED toggles ~3/s) and `bram_chk`
(512x8 BRAM mapped to BRAM slice 0; the design writes `addr^0x5A` to all 512 words in the first 512 clocks and reads them back
forever; LED blinks slowly, toggle every 0.67 s, only if the read-back matches, steady off if BRAM reads 0).
**Limitation:** the open flow has no BRAM init data in the bitstream (`brams.txt`: `init none`), so BRAM content is written
by the fabric after each configuration, not loaded with the bitstream. If KargJonas's BRAM content comes from the bitstream
(init data), this test does not cover that case.

| Look | Sequence | Result (user, FPGA LED) |
|---|---|---|
| 1 | cold-ish load of bram_chk, mode C | slow blink = BRAM OK |
| 2 | plain design, then warm reload of bram_chk, mode C (PWR+EN low) | slow blink = BRAM OK |
| 3 | plain design, then warm reload of bram_chk, mode K (EN high, PWR low) | slow blink = BRAM OK |

CONFIG (GPIO0) behaved identically in all loads (low at once, high after the stream, 0 extra clocks).
Conclusion: with a fabric-written BRAM, the current sequence (EN+PWR low) leaves the BRAM working after a warm reload on the
Lite; the difference between C and K is not visible. KargJonas's claim is neither confirmed nor refuted for bitstream-initialised
BRAM; it would need a design with init data (needs a flow/bitstream with BRAM init, e.g. Go Configure output). Caveat: the three
answers came back within ~1 minute of each other; look 2/3 saw the plain design for only ~3 s before the reload.
Proposed patch (not applied): `docs/bram_warm_patch.diff` — drive EN high before PWR low and never pull EN low in
`slg_configure_bb`. `shrike-fi/src` uses the same shared `slg47910.c`, so the same change would apply to the Fi; the Fi
was not tested, and its earlier failed second load (EN+PWR low together, 100 ms) makes mode K worth a try there.

## Fi BRAM warm reload (Shrike-Fi, 2026-12-25, step S3) — PASS
Board: Shrike-Fi (ESP32-S3, DFU 1209:0001, both cables attached), current firmware unchanged (no app flash, alt0 never written; stored design = blink_ext).
Designs: `fpga/build/bram_chk/bitstream_spi.bin` (md5 of bitstream.bin a6631c4f...; the 46408-byte `_spi.bin` is the DFU file) and `blink_fast`. Loads via `dfu-util -S <fi-serial> -a 1 -D <file>`; every transfer "Download done", exit 0.
Pitfall: first attempt used the plain `bitstream.bin` (45056 B) -> "Download 0 bytes failed", exit 74 (vendor-specific test: needs the 46408-byte `_spi.bin` with preamble/sync/trailer). That look was discarded (the LED then showed the stored fast design, FAST).
| Look | Sequence | Result (user, FPGA LED by BOOT) |
|---|---|---|
| 1 | bram_chk via alt1 (CRAM), redo with _spi.bin | slow blink = BRAM OK |
| 2 | blink_fast via alt1, 15 s running, then bram_chk via alt1 (warm reload, PWR+EN low, current sequence) | slow blink = BRAM OK |
| 3 | EN-high variant (bram_warm_patch.diff) | not needed, skipped (needs firmware build + app flash) |
Conclusion: same as the Lite — with a fabric-written BRAM the current sequence (PWR+EN low) leaves the BRAM working after a warm reload on the Fi; plain design ran 15 s before the reload (better than the Lite's ~3 s).
**Limitation:** the open flow has no BRAM init data in the bitstream (`init none`), so BRAM content is written by the fabric after each configuration; KargJonas's bitstream-initialised BRAM case is not covered.
Board end state: bram_chk running from CRAM (slow blink); flash alt0 untouched, a reset returns to the stored blink_ext.
