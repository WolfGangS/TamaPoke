# PWR sleep on the 1.75C: status and plan

Branch `feature/175C-deepsleep`. Fork addition: the new files are
`pwrsleep.h` and `pwrsleep.cpp`, with small `#if PWR_SLEEP_MODE` hooks in
`TamaPoke.ino`, `pin_config.h` and `audio.*`.

## Goal

A PWR tap puts the board into a low-power state where only the clock keeps
running: screen fully off, nothing drawn. The next tap wakes it, and the game
catches up on the time that passed (stats, age), as it would on a board with a
clock chip.

## What has been done

- **The `PWR_SLEEP_MODE` compile flag** (`pin_config.h`):
  - 0: no sleep. The tap only darkens the screen, as upstream does.
  - 1: light sleep. RAM is kept, and on wake the game replays the missed
    minutes through `Pet::update`.
  - 2: deep sleep. Waking is a restart, and the time off is applied through
    `Pet::syncClock`.
  - `BOARD_175C` defaults to 1; every other board defaults to 0.
- **How the PWR button is read:** GPIO3 reads HIGH only while PWR is held. It
  is the wake source in light sleep (GPIO wakeup) and in deep sleep (ext0).
- **`pwrSleepNow(why)`** (`TamaPoke.ino`):
  - Refuses to sleep during a battle, a LAN link, a transfer, an evolution or
    a ceremony.
  - Saves first: deep sleep always saves; light sleep only flushes a save that
    is already waiting (NVS wear).
  - Powers down the IMU and touch (with the touch interrupt detached first),
    sets the panel brightness to 0 and sends display off.
  - Both modes put the ES8311 codec in standby (`audioSuspend()`,
    Espressif's suspend sequence over I2C). After light sleep
    `audioResume()` sets it up again; after deep sleep the restart's
    `audioBegin()` does.
- **Idle 90 s:** on battery, the idle timer triggers the same sleep as a PWR
  tap instead of dimming. Not on USB, so the serial console keeps working.
- **Fixes found on hardware:**
  - Waking now accepts the GPIO wake cause even when the pin already reads
    low.
  - A PWR tap within 1.5 s of waking is ignored, so the latched waking press
    doesn't put the board straight back to sleep.
  - The crash on the second sleep was an interrupt storm: `touch.sleep()`
    drives the touch interrupt line low. Fixed by detaching the interrupt
    first.
- **Debug log, now removed:** for the hardware tests, a ring log in RTC
  memory (`SLEEPLOG`) recorded the battery mV and % before and after each
  sleep, the reset code at boot, which PMU outputs were on, and the seconds
  slept. It was tagged `SLEEPDEBUG` and taken out once testing was done. The
  plain `pwrLog` lines on Serial remain.
- **Verified:**
  - Builds (175, 175c light, 175c deep, 175c none) all compile.
  - The emulator test suite passes 65/0 with the codec standby in both
    modes and the debug log removed.
  - 11+ light-sleep cycles in a row on hardware with no crash.

## Test results so far

- **Light sleep overnight:**
  - Slept 37,947 s (10.5 h). Battery 4027 mV → 3745 mV, about 27 mV/h. That
    is roughly 3%/h, so a full charge would last only 1–1.5 days in sleep.
    Much worse than the estimated 0.5–2 mA (10 days to 6 weeks).
  - It woke only when PWR was tapped. The pet's stats advanced correctly.
  - The clock was about 7 min fast after ~11 h (~1%).
- **Deep sleep (23 December 2026):**
  - Slept 12,514 s (3.5 h). Battery 4026 mV → 3913 mV, about 32 mV/h. The
    gauge read 80% → 65%, about 4%/h.
  - The clock was about 3 min fast (~1.4%, against light sleep's ~1.0%).
  - Short wakes and restarts all worked (reset code 8 each time).
  - **Conclusion:** the drain matches light sleep. In deep sleep the ESP32
    draws ~10 µA, with the radio and CPU off, so the drain comes from parts
    on the 3.3 V supply that stay powered in both modes. The ESP32's sleep
    mode is not the problem, and the wireless chip and PSRAM are unlikely
    causes.
- **Deep sleep with ALDO1 switched off (23 December 2026): failed.**
  - On the 1.75C, ALDO1 (net A3V3) feeds the ES8311 and an unused ES7210
    microphone chip. Switching it off took the I2C bus down: after the
    restart the PMU didn't answer (`rails boot: no PMU`), so ALDO1 couldn't be
    switched back on. Audio stayed dead and sleep became unreliable.
  - Recovery: a full PMU restart (hold PWR until the board is off, then
    press it again) brings ALDO1 back.
  - The code was removed. Never switch ALDO1 off on this board.
- **Deep sleep with the codec in standby (23–24 December 2026):**
  - Slept 72,993 s (20.3 h). Battery 4036 mV → 3948 mV, about 4.3 mV/h,
    against 32 mV/h without the standby. The gauge read 83% → 69%, about
    0.7%/h, so a full charge would last roughly 6 days asleep. The sleep
    started a minute after unplugging from the charger, so part of the drop
    is the cell settling, and the real drain is a little lower.
  - Audio and the PMU came back after every restart.
  - The clock was about 30 min fast over roughly 20–25 h (~2–2.5%).
  - **Conclusion:** the ES8311 was most of the drain.
- **Light sleep with the codec in standby (24–25 December 2026):**
  - Slept 33,232 s (9.2 h). Battery 4053 mV → 4045 mV, only 8 mV, and the
    gauge stayed at 82%. That is within the ±20–30 mV reading jitter, so the
    drain is under about 1–3 mV/h, too small to measure overnight. A full
    charge should last well over a week asleep.
  - Sound came back after every wake, with no restart.
  - The clock was about 7 min fast over 9.2 h (~1.3%).
  - **Conclusion:** light sleep is at least as good as deep sleep now, and
    wakes in about a second with no restart. It stays the 1.75C default.
- **The schematic** (`hardware/schematic` in the Waveshare 1.75C source):
  - BLDOIN, BLDO1 and BLDO2 are unconnected. BLDO1 does not power the screen
    on this board, unlike the 1.75.
  - The screen, touch and IMU run from VCC3V3 (DCDC1), which also powers the
    ESP32 and can't be switched off.
  - ALDO2–4 and DC2–4 go to nothing. Even so, `rails` shows every output on
    except DC5.
- **The fuel-gauge percentage is unreliable** (70% → 19% → 52% within a
  minute). Compare voltages, not percentages.

## What is left: the power drain

1. ~~Read the deep-sleep result.~~ Done: the drain matches light sleep, so
   the parts left powered are to blame.
2. ~~Audio chip.~~ Done: ES8311 standby before deep sleep cut the drain from
   32 to about 4.3 mV/h. Switching ALDO1 off instead broke the I2C bus (see
   above).
3. ~~Codec standby in light sleep too.~~ Done: overnight drain too small to
   measure. Light sleep stays the default.
4. **Smaller savings still possible** (probably not worth the risk now):
   - Switch off PMU outputs that power nothing (ALDO2–4, BLDO1–2, DC2–4,
     DLDO1–2, CPUSLDO), but only after checking each against the schematic.
     Never ALDO1 or DC1.
   - The unused ES7210 mic chip on ALDO1 may be idling in a costly state; it
     could be put in its own power-down over I2C.
   - The fixed cost of PWR sensing: the BSS138 holds GPIO3 low against a 10K
     pull-up, about 0.3 mA all the time. Small and unavoidable.
   - The touch and motion sensors: check that they really reach their lowest
     power state.
   - PSRAM: its self-refresh cost in light sleep.
   - The wireless chip (WiFi / ESP-NOW):
     - Only LAN battles switch it on, and `lanLeave()` → `linkNowEnd()`
       switches it off.
     - Possible gap: `lan.live()` is false once a link is lost or refused, so
       sleep is allowed, but the radio may still be on if `linkNowEnd()`
       wasn't called. Trace those paths.
     - Not the cause of the overnight drain, since there was no LAN battle.
5. **Measuring any further change** needs a sleep of a day or more, unplugged
   for a few minutes first, since the drain is now below the reading jitter
   overnight. Battery logging would have to be added back for it.

## What is left: everything else

- **Clock drift (1–2.5% fast in sleep):** sleep uses the internal RC slow
  clock, and the board has no 32 kHz crystal.
  - Four readings: about 1.0% (light), 1.4% (deep), 2–2.5% (deep, 20 h)
    and 1.3% (light, 9 h).
    Always fast, but by different amounts each time, probably with
    temperature. A fixed correction factor would still leave large errors.
  - Options: sync over WiFi (NTP) on wake; learn the drift from the user's
    clock corrections after sleeping; or switch the slow clock to the
    internal 8MD256 source (steadier, costs some sleep current, and may not
    be changeable from the Arduino core).
- ~~Decide the default mode.~~ Light sleep.
- ~~Remove the debug code.~~ Done.
- Possibly rename the branch to `feature/175C-sleep`.
- Not requested: silencing the startup jingle on a deep-sleep wake.
