#pragma once
// PWR tap -> sleep, on boards where the PWR button also reaches a GPIO
// (PWR_SENSE_PIN, pin_config.h). Fork addition; see docs/board-175c.md.
//
// PWR_SLEEP_MODE (pin_config.h):
//   0 / unset: a PWR tap only darkens the screen, as upstream.
//   1 light sleep: RAM stays powered and the firmware resumes where it was.
//     Pet::update() then replays every minute missed, with the normal rules.
//   2 deep sleep: only the clock runs; the next press restarts the firmware
//     and the boot path (Pet::syncClock) applies the gap, as after a
//     power-off. Lowest standby current; a full restart to wake.
// In both, display, touch, steps and the audio codec are off and only PWR
// wakes the board.
#include "pin_config.h"

#if PWR_SLEEP_MODE
#ifndef PWR_SENSE_PIN
#error "PWR_SLEEP_MODE needs PWR_SENSE_PIN: a GPIO that reads PWR"
#endif
#if PWR_SLEEP_MODE != 1 && PWR_SLEEP_MODE != 2
#error "PWR_SLEEP_MODE is 0 (none), 1 (light) or 2 (deep)"
#endif

// TamaPoke.ino: saves, switches the display, touch and step counter off and
// sleeps; called on a PWR tap, and after POWER_DIM1_MS idle on battery. `why`
// is logged. True if it slept (and, in light sleep, has woken and switched them
// back on); false if now is not a safe time, so a tap should just darken the
// screen and the idle dimming carries on as usual.
bool pwrSleepNow(const char *why);

// printf to Serial with the uptime in front.
void pwrLog(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

// Light sleep until PWR is pressed and released. Returns after the wake, with
// the PMU's record of the waking press dropped.
void pwrLightSleep();
// Deep sleep until PWR. Does not return.
void pwrDeepSleep();
// Called once in setup(), after pwrSetup(): undoes the deep-sleep pin hold,
// and after a deep-sleep wake drops the waking press, so it does not
// immediately switch the screen back off.
void pwrSleepAfterBoot();
#endif
