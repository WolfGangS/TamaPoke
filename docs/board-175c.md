# TamaPoke on the ESP32-S3-Touch-AMOLED-1.75C

The 1.75C is a different board from the 1.75 TamaPoke was written for. It has the
same display, touch, power, audio and motion chips, but:

- **No microSD slot.** Sprites live in the board's own flash instead, compressed.
- **No PCF85063 clock chip.** The ESP32's own clock keeps the time instead.
- **Different pins:** display reset GPIO1, touch reset GPIO2, audio MCLK GPIO16.
  The 1.75's SD pins (GPIO1–3) are the 1.75C's resets, so the SD card code never runs on it.
- 32 MB of flash. The build still uses the 16 MB layout; the extra half is unused for now.

All of this is selected at build time with `BOARD_175C` (see `pin_config.h`). The
regular 1.75 build is unaffected.

## Building and flashing

```bash
bash tools/flash.sh --board 175c --monitor
```

If the screen stays dark after flashing and a reset prints `waiting for download`,
the board stayed in download mode: unplug USB, hold **PWR** for about 10 seconds,
then plug back in without pressing **BOOT**.

### First time only: clear the factory data

The factory firmware leaves files where TamaPoke keeps its Party/Box saves, and
TamaPoke will not write over a save area it does not recognise. Erase that region
once, with the board in download mode (hold BOOT while plugging in):

```bash
esptool -p /dev/ttyACM0 --before no-reset --after no-reset erase-region 0xF50000 0xB0000
```

Back up the whole flash first if you may want the factory firmware again:
`esptool -p /dev/ttyACM0 read-flash 0 ALL factory_32MB.bin`.

## Installing the sprites

With TamaPoke running and the board on USB:

```bash
python3 tools/unpack_bundle.py   # once per checkout: fills tools/sdcard/mons
python3 tools/send_flash.py      # builds the store (~5.8 MB) and installs it
```

Every sprite (normal and shiny) and the gallery thumbnails are packed into one
image, about 5.8 MB instead of 290 MB, and written into the `ffat` partition. The
install is all-or-nothing: if it is interrupted, the board shows "No sprites"
until you run it again; it never keeps a half-written store. Updating the firmware
later does not touch the sprites.

`python3 tools/send_flash.py --info` shows what the board holds, `--erase`
removes it, and `--out store.bin` builds the image without sending it.

## The PWR button

On the 1.75C, PWR is also wired to GPIO3 (high while held), so a tap can put the
board properly to sleep, and only another PWR tap wakes it. A touch cannot wake
it, so it cannot switch itself on in a pocket. Display, touch and the step
counter are off while it sleeps. Set at build time with `PWR_SLEEP_MODE`:

| `PWR_SLEEP_MODE` | A PWR tap | Waking |
|---|---|---|
| `1` (1.75C default) | Light sleep: memory kept, only the clock and the PWR pin awake | Instant, back on the same screen. The minutes asleep are replayed with the normal rules, as if the screen had been dark. |
| `2` | Deep sleep: only the clock runs | A restart (1–2 s, with the startup jingle); the time asleep is applied as after a power-off. Uses the least battery. |
| `0` (1.75 default) | Darkens the screen; the firmware keeps drawing at a slower pace | A tap or a touch |

With `1` or `2`, the board also goes to sleep by itself after 90 seconds
untouched on battery, instead of dimming. On USB it dims as before, so the
serial console and `tools/send_flash.py` find it awake.

The tap only darkens the screen, as with `0`, during a battle, a link battle, a
transfer, an evolution or a farewell, so nothing is cut short. To build deep
sleep: `arduino-cli compile ... --build-property "compiler.cpp.extra_flags=-DBOARD_175C -DPWR_SLEEP_MODE=2"`
(and the same for `compiler.c.extra_flags`).

In light sleep the USB serial port stays connected but goes quiet until PWR
wakes the board; in deep sleep it drops out and comes back after the restart.

## What does not work yet

- **Cries:** the 9.7 MB cry pack does not fit next to the sprites in the 16 MB
  layout, so creatures are silent apart from music and sound effects.
- **The web installer** still installs packs to an SD card only. Use
  `tools/send_flash.py` for now.
- **Time while switched off:** a short PWR press only turns the screen off and
  the pet keeps living, but after a real power-off (holding PWR, or a flat
  battery) the clock resumes from the last saved time. Set it again in SETTINGS.

## How the sprite compression works

Sprites are stored as `TPZ1`: a wrapper around the unchanged sprite file. Runs of
transparent pixels are shortened, then zlib compresses the rest. The ESP32-S3's
ROM already contains the zlib decoder, so unpacking costs no firmware space, and
it happens once per species change, not per frame. See `tpz.h`, `spritestore.h`
and `compression-plan.md`.
