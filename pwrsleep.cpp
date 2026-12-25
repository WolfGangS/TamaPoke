// PWR tap -> sleep (pwrsleep.h). Fork addition.
#include "pwrsleep.h"

#if PWR_SLEEP_MODE
#include <Arduino.h>
#include <esp_sleep.h>
#include <driver/gpio.h>
#include <driver/rtc_io.h>
#include <stdarg.h>
#include "rtcbat.h"
#include "audio.h"

void pwrLog(const char *fmt, ...) {
  char line[160];
  int n = snprintf(line, sizeof(line), "[%lus] ", (unsigned long)(millis() / 1000));
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(line + n, sizeof(line) - n, fmt, ap);
  va_end(ap);
  Serial.println(line);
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
  audioSuspend();  // most of the sleep drain (deep sleep test: 32 -> 4.3 mV/h)
  pwrLog("sleep: light sleep until PWR, codec in standby");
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
      break;
    }
  }
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
  gpio_wakeup_disable((gpio_num_t)PWR_SENSE_PIN);  // cpuLightSleep() arms its own
  audioResume();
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
  // The codec keeps its supply (ALDO1: cutting it takes the I2C bus down with
  // it); standby instead. audioBegin() sets it up again after the restart.
  audioSuspend();
  pwrLog("sleep: deep sleep until PWR, codec in standby");
  Serial.flush();
  delay(20);
  esp_deep_sleep_start();
}

void pwrSleepAfterBoot() {
  gpio_hold_dis((gpio_num_t)PA);  // or audioBegin() could not drive the amp
  gpio_deep_sleep_hold_dis();
  if (esp_sleep_get_wakeup_cause() != ESP_SLEEP_WAKEUP_EXT0) return;
  dropWakingPress();
  pwrLog("sleep: woken by PWR (deep)");
}
#endif
