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
