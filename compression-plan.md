# Compressed sprites: plan

Goal: make the sprite art small enough to live in the board's own flash, so TamaPoke shows Pokémon on boards with no microSD slot (the ESP32-S3-Touch-AMOLED-1.75C) without changing how sprites look or animate.

Branch: `feature/175C-sprites`, built on `feature/175C-compat`.

## Guiding principle: stay easy to merge from upstream

- Make as few changes to existing upstream files as possible, so `git merge upstream/main` stays simple.
- Put new code in new files (decoder, flash store, tools, commands). Edits to existing files are small, clearly marked hooks: a call, an `#if`, a new branch in a command handler.
- Don't move, rename, reformat or refactor upstream code, even where it would be tidier. Leave existing TPK2 and SD paths as they are and add next to them.
- Board-specific behaviour stays behind `BOARD_175C` / `HAS_SD`-style flags in `pin_config.h`, so the 1.75 build stays byte-for-byte as upstream where possible.
- Keep each change small enough that it could be offered upstream as its own PR.

## Findings so far

- The 1.75C has no TF/microSD slot. It does have 32 MB flash (vs 16 MB on the 1.75) and the same main chips: CO5300, CST9217, AXP2101, ES8311, QMI8658, ESP32-S3R8 with 8 MB PSRAM. It has no PCF85063 clock chip, and some of its pins differ (see Phase 0).
- Today all sprite art streams from SD: 9 region packs + cries = 308.6 MB of data, 2,984 files, about 365 MB on a FAT card.
- Sprite files (`TPK2`, from `tools/pack_pmd.py`) are raw 8-bit indexed frames: up to 12 actions, 40–60 frames, 10–13 colours, and about 89% transparent pixels, because every frame is padded to the action's bounding box.
- Examples: Pikachu 155 KB → 5 KB with zlib; Charizard 175 KB → 6 KB; Rayquaza 759 KB → 17 KB.
- The chosen method is run-length (transparent runs) followed by zlib. It is within 0.4–0.6 MB of zstd, and its decoder (miniz `tinfl`) is already in the ESP32-S3 ROM: no new library, no firmware growth.
- It is packaged as `TPZ1`, a compression wrapper around an unchanged file, not as a new sprite format. A "TPK3" of ours could clash with a future upstream TPK3; `TPZ1` claims no sprite version and no `TPZ` tag exists in the project (it uses `TPAK`, `TPK1`, `TPK2`, `TPTH`).
- Measured on all 1,951 sprite files: the `TPZ1` method (whole-file `0xFF` run-length, then zlib) gives 289.3 MB → 5.61 MB, and every file unpacks byte-for-byte identical. The frame-aware variant was about 5.4 MB.
- `thumbs.bin` compresses from 1.07 MB to 0.18 MB. Cries (ADPCM) barely compress: 9.7 MB → 8.7 MB.
- `PmdMon::load` (`sdmon.cpp`) already reads a whole sprite into PSRAM once per species change and draws frames from that copy. So unpacking happens only at load time; drawing is unchanged.
- Measured on the 1.75C (flash read + ROM zlib + run-length expand): Typhlosion #157, 4,130 → 153,361 bytes in 20 ms; Rayquaza #384, the largest, 10,591 → 776,753 bytes in 94 ms. Once per species change, never per frame; about 11 KB of temporary RAM for the decoder.
- The existing `ffat` partition (0x610000, 9.25 MB) is unused by the firmware. Sprites and thumbnails (about 5.6 MB) fit in it on both boards, with no partition offsets moved, so AGENTS.md §3.4 still holds.
- On the 1.75C, `ffat` still holds about 6 MB of factory files, so installing sprites must always erase it first.

## Estimate

All 1,951 sprite files (normal and shiny), 289.3 MB raw:

| Method | Total | Notes |
| -- | -- | -- |
| Current (raw) | 289.3 MB | -- |
| Empty-pixel run-length only | 42.5 MB       | Simplest possible decoder, but still too big for flash |
| LZ4 / LZ4-HC                | 12.6 / 9.0 MB | Fastest to unpack, worst size                          |
| zlib (level 6 / 9)          | 8.4 / 7.7 MB  |                                                        |
| Run-length, then zlib       | 5.4 MB        | Empty-pixel runs squeezed first, then zlib (frame-aware) |
| TPZ1: whole-file run-length, then zlib | 5.61 MB | Chosen: works on any file, unpacks byte-identical   |
| zstd -19                    | 5.0 MB        | Smallest                                               |

## Phase 0: hardware check (done, on `feature/175C-compat`)

- The 1.75C pins differ: display reset GPIO1, touch reset GPIO2, audio MCLK GPIO16. GPIO3 is a power-key sense line, and GPIO39–42 only reach test pads.
- Added a `BOARD_175C` build option (`bash tools/flash.sh --board 175c`). It sets those pins, skips SD setup (`HAS_SD 0`, because the 1.75's SD pins are the 1.75C's resets) and uses the ESP32's own clock (`HAS_RTC 0`).
- Before the first boot, erase 0xF50000–0xFFFFFF once. The factory firmware leaves files there, and TamaPoke will not write Party/Box saves over an area it does not recognise.
- Display, touch, battery/PWR, sound, step counter and the clock all work on the 1.75C. The clock keeps time while running or with the screen off, and resumes from the last saved time after a real power-off.
- Full test suite passes (64/64) with these changes.

## Step 1: the TPZ1 compression wrapper (done)

- New `tpz.h`/`tpz.cpp`. A `TPZ1` file is: the 4-byte tag `TPZ1`, the unpacked size, a CRC-32 of the unpacked bytes, then a zlib stream of the original file with runs of `0xFF` shortened to `0xFF, count`.
- Unpacking gives back the exact original file, with the size and CRC checked and every write bounds-checked. It knows nothing about TPK2, so it can carry any file: TPK2 today, thumbnails (`TPTH`), older `TPK1`, or a future upstream format.
- `PmdMon::load` (firmware) and its emulator copy in `tools/emu/host_impl.cpp` each get a small hook: if the data starts with `TPZ1`, unpack it, then carry on with the existing code unchanged. Thumbnail loading gets the same hook.
- The firmware uses ROM `tinfl`, and the emulator uses the same miniz code on the desktop.

## Step 2: packing tools (done)

- `tools/tpz.py` wraps existing files (sprites and `thumbs.bin`) as `TPZ1`, with no new downloads and no change to what is inside.
- Host check: `python3 tools/tpz.py check` round-trips all 1,951 files byte-identical (290.4 MB → 5.80 MB).
- Instead of per-region bundles in `web/`, `tools/send_flash.py` builds the whole store image from `tools/sdcard/mons` on demand (5.83 MB, 1,951 entries). Nothing new is committed to `web/`.

## Step 3: the flash sprite store (done)

- `spritestore.h` (header-only, so the native test runs the same code) and `spritestore.cpp` (firmware glue). The store sits inside `ffat`: a 4 KB header sector, a sorted directory (dex, kind, offset, length), then the TPZ1 blobs. Reads use `esp_partition_read`, a few KB per sprite.
- The header sector is erased first and written last, only after the image's transfer CRC and a read-back CRC of the flash both match. An interrupted install leaves no store, never a broken one. Boot CRC-checks the whole image once.
- Built only when `HAS_SPRITE_STORE` is set (`pin_config.h`, defaults to `!HAS_SD`, so on for the 1.75C and off for the 1.75).
- Sprite lookup: the SD card when one is mounted, otherwise the flash store. Thumbnails and region detection (`gRegionArt`) follow the same rule. With no store, every region stays enabled, as before.
- Upstream hooks are in `sdmon.cpp` only: `PmdMon::load`'s parsing became `PmdMon::parse` (no lines moved), plus small `#if HAS_SPRITE_STORE` branches in thumbnail loading, region scan, the no-SD boot path and the serial command handler.
- Cries stay SD-only for now (8.7 MB doesn't fit alongside the sprites).

## Step 4: installing sprites onto the board (serial and script done; web installer not yet)

- Serial commands `STORE INFO`, `STORE BEGIN <bytes> <crc>`, `STORE DATA` (2 KB chunks with `#` acks, like `PUT`), `STORE COMMIT`, `STORE ERASE`.
- `tools/send_flash.py` builds the image and installs it over USB (`--info`, `--erase`, `--out`).
- Not done yet: the web installer (`web/packs.js`, `installer.js`) still installs to SD only.

## Step 5: tests, measurements, docs (done)

- `tools/emu/tests/tpz_test.cpp` runs natively in esp-emu: the ROM zlib decoder, and installs into the real `ffat` partition. 35 checks: run-length edge cases, Python-written TPZ1 decoded byte-identical, bad magic/size/CRC, corrupt and cut-off zlib, header and directory checks, install and commit, a cold boot, an interrupted install, a wrong CRC, flash damaged after install, and erase. Negative-checked: removing the decoder's CRC check makes it fail.
- The desktop emulator is unchanged: it reads sprites from `tools/sdcard/mons` as before.
- Docs: `docs/board-175c.md`, linked from the README's Hardware section (two added lines).
- On the 1.75C: the store installed and verified (1,951 entries, all 9 regions, CRC matching the host image). Typical sprite 20 ms, Rayquaza 94 ms (see Findings).
- Run the full suite, both board builds, `check_installer.py` and `check_packs.mjs`. Add README notes for the 1.75C, and screenshots if any screen changes.

## Decisions

- The 1.75 does not get the flash store by default (`HAS_SPRITE_STORE` follows `!HAS_SD`), which keeps its build as close to upstream as possible. Building it with `-DHAS_SPRITE_STORE=1` would enable it.
- The store installs as one batch (all regions, one image). An image can still hold any subset of regions, and region detection unlocks only the ones present.

## Open questions

- Later: cries on the 1.75C would need the 32 MB layout (`FlashSize=32M` and a partition added above 0xFF0000, without moving any existing offsets).
