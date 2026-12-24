// PWR tap -> sleep (pwrsleep.h). Fork addition.
#include "pwrsleep.h"

#if PWR_SLEEP_MODE
#include <Arduino.h>
#include <esp_sleep.h>
#include <driver/gpio.h>
#include <driver/rtc_io.h>
#include <stdarg.h>
#include <time.h>
#include "rtcbat.h"
#include "audio.h"

// SLEEPDEBUG begin: the RTC-memory log and SLEEPLOG, for testing sleep on the
// 1.75C. Remove every SLEEPDEBUG block and line when done (grep SLEEPDEBUG).
#define PWR_LOG_BYTES 3072
#define PWR_LOG_MAGIC 0x534C4F47u  // "SLOG"
RTC_NOINIT_ATTR static uint32_t logMagic;
RTC_NOINIT_ATTR static uint32_t logHead;   // next byte to write
RTC_NOINIT_ATTR static uint32_t logBoots;  // starts since the log was last empty
RTC_NOINIT_ATTR static char logBuf[PWR_LOG_BYTES];
RTC_NOINIT_ATTR static uint32_t deepSleptAt;  // clock when deep sleep began

static void logReset() {
  memset(logBuf, 0, sizeof(logBuf));
  logHead = 0;
  logBoots = 0;
  logMagic = PWR_LOG_MAGIC;
}

static void logPut(const char *p) {
  for (; *p; p++) {
    logBuf[logHead] = *p;
    logHead = (logHead + 1) % PWR_LOG_BYTES;
  }
}

// Each line gets "b<start number since SLEEPLOG CLEAR> " in front.
static void logAppend(const char *line) {
  if (logMagic != PWR_LOG_MAGIC || logHead >= PWR_LOG_BYTES) logReset();
  char tag[16];
  snprintf(tag, sizeof(tag), "b%lu ", (unsigned long)logBoots);
  logPut(tag);
  logPut(line);
  logPut("\n");
}

static void logBoot() {
  if (logMagic != PWR_LOG_MAGIC || logHead >= PWR_LOG_BYTES) logReset();
  logBoots++;
  pwrLog("boot: reset code %d", (int)esp_reset_reason());
}

// For the overnight battery comparison. Read with the display already off,
// before sleep and before it comes back on after, so both readings are taken
// at the same near-idle load.
static void logRails(const char *when) {
  char r[160];
  pmuRails(r, sizeof(r));
  pwrLog("rails %s: %s", when, r);
}

static void logBattery(const char *when) {
  pwrLog("bat %s: %d mV, %d%%%s%s", when, batMillivolts(), batPercent(),
         usbPresentNow() ? ", USB" : "", batCharging() ? ", charging" : "");
}

bool pwrSleepCommand(const String &line) {
  if (line == "SLEEPLOG CLEAR") {
    logReset();
    Serial.println("SLEEPLOG cleared");
    return true;
  }
  if (line != "SLEEPLOG") return false;
  if (logMagic != PWR_LOG_MAGIC) {
    Serial.println("SLEEPLOG empty (lost at power-off)");
    return true;
  }
  Serial.println("SLEEPLOG begin (reset codes: 1 power on, 3 software, 4 panic, 5 int wdt, 6 task wdt, 7 wdt, 8 deep sleep, 9 brownout, 11 USB e.g. after flashing)");
  // oldest first: from the head round to just before it, skipping the
  // unwritten (zero) part and a line cut in half by the wrap
  bool started = logBuf[logHead] == 0;
  for (uint32_t i = 0; i < PWR_LOG_BYTES; i++) {
    char c = logBuf[(logHead + i) % PWR_LOG_BYTES];
    if (!c) continue;
    if (!started) { if (c == '\n') started = true; continue; }
    Serial.write(c);
  }
  Serial.println("SLEEPLOG end");
  return true;
}
// SLEEPDEBUG end

void pwrLog(const char *fmt, ...) {
  char line[160];
  int n = snprintf(line, sizeof(line), "[%lus] ", (unsigned long)(millis() / 1000));
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(line + n, sizeof(line) - n, fmt, ap);
  va_end(ap);
  Serial.println(line);
  logAppend(line);  // SLEEPDEBUG
}

// 1.75C schematic: PWR pulls the PMU's PWRON low, which turns off a BSS138
// that otherwise holds SYS_OUT (GPIO3) low against a 10K pull-up. So the pin
// reads HIGH only while PWR is held, and needs no internal pull either way.
static bool pwrHeld() { return digitalRead(PWR_SENSE_PIN) == HIGH; }

static void waitForRelease(uint32_t maxMs) {
  const uint32_t t0 = millis();
  while (pwrHeld() && millis() - t0 < maxMs) delay(10);
  delay(30);  // let the contact settle
}

// The PMU latches the short press on release; drop it so the press that woke
// the board is not read as a tap that switches the screen back off.
static void dropWakingPress() {
  pinMode(PWR_SENSE_PIN, INPUT);
  waitForRelease(3000);
  delay(50);
  pwrPoll();
  pwrShortPressed();
  pwrLongPressed();
}

void pwrLightSleep() {
  pinMode(PWR_SENSE_PIN, INPUT);
  waitForRelease(3000);  // a press still held would wake it straight back up
  digitalWrite(PA, LOW);
  // Only PWR: not the timer cpuLightSleep() leaves armed, not the touch line.
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
  gpio_wakeup_disable((gpio_num_t)TP_INT);
  gpio_wakeup_enable((gpio_num_t)PWR_SENSE_PIN, GPIO_INTR_HIGH_LEVEL);
  esp_sleep_enable_gpio_wakeup();
  logBattery("before");  // SLEEPDEBUG
  pwrLog("sleep: light sleep until PWR");
  Serial.flush();
  delay(20);
  const uint32_t t0 = millis();
  for (;;) {
    esp_light_sleep_start();
    const esp_sleep_wakeup_cause_t why = esp_sleep_get_wakeup_cause();
    const int pin = digitalRead(PWR_SENSE_PIN);
    // The GPIO source is armed for PWR alone, so it counts even if the pin has
    // already dropped by the time it is read back.
    if (why == ESP_SLEEP_WAKEUP_GPIO || pin == HIGH) {
      pwrLog("sleep: woken by PWR after %lu s (cause %d, pin %d)",
                    (unsigned long)((millis() - t0) / 1000), (int)why, pin);
      logBattery("after");  // SLEEPDEBUG
      break;
    }
    pwrLog("sleep: woken by something else (cause %d, pin %d), back to sleep", (int)why, pin);  // SLEEPDEBUG
  }
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
  gpio_wakeup_disable((gpio_num_t)PWR_SENSE_PIN);  // cpuLightSleep() arms its own
  dropWakingPress();
}

void pwrDeepSleep() {
  pinMode(PWR_SENSE_PIN, INPUT);
  waitForRelease(3000);
  // The speaker amp's enable pin would float in deep sleep; hold it off.
  digitalWrite(PA, LOW);
  gpio_hold_en((gpio_num_t)PA);
  gpio_deep_sleep_hold_en();
  rtc_gpio_pullup_dis((gpio_num_t)PWR_SENSE_PIN);
  rtc_gpio_pulldown_dis((gpio_num_t)PWR_SENSE_PIN);
  esp_sleep_enable_ext0_wakeup((gpio_num_t)PWR_SENSE_PIN, 1);
  logBattery("before");  // SLEEPDEBUG
  deepSleptAt = (uint32_t)time(nullptr);  // SLEEPDEBUG
  logRails("before");  // SLEEPDEBUG
  // The codec keeps its supply (ALDO1: cutting it takes the I2C bus down with
  // it); standby instead. audioBegin() sets it up again after the restart.
  audioSuspend();
  pwrLog("sleep: deep sleep until PWR, codec in standby");
  Serial.flush();
  delay(20);
  esp_deep_sleep_start();
}

void pwrSleepAfterBoot() {
  logBoot();  // SLEEPDEBUG
  gpio_hold_dis((gpio_num_t)PA);  // or audioBegin() could not drive the amp
  gpio_deep_sleep_hold_dis();
  logRails("boot");  // SLEEPDEBUG
  if (esp_sleep_get_wakeup_cause() != ESP_SLEEP_WAKEUP_EXT0) return;
  dropWakingPress();
  pwrLog("sleep: woken by PWR (deep)");
  pwrLog("sleep: slept %lu s", (unsigned long)((uint32_t)time(nullptr) - deepSleptAt));  // SLEEPDEBUG
  logBattery("after");  // SLEEPDEBUG
}
#endif
