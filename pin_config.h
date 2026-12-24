#pragma once

// Pines oficiales de la Waveshare ESP32-S3-Touch-AMOLED-1.75
// Fuente: github.com/waveshareteam/ESP32-S3-Touch-AMOLED-1.75 (libraries/Mylibrary/pin_config.h)
//
// Build with -DBOARD_175C for the ESP32-S3-Touch-AMOLED-1.75C (tools/flash.sh
// --board 175c). Per its schematic and Waveshare's board_config/pin_config.h it
// has no TF slot, and the 1.75's SD pins are wired elsewhere: GPIO1 is the
// display reset, GPIO2 the touch reset, GPIO3 a power-key sense line. Starting
// SD_MMC there would clock the touch reset and pulse the display reset, so the
// 1.75C build has HAS_SD 0 and never touches those pins as SD. GPIO39-42, the
// 1.75's resets and MCLK, only reach test pads on the 1.75C. It also has no
// PCF85063 clock chip, so it builds with HAS_RTC 0.

#define XPOWERS_CHIP_AXP2101

// Pantalla AMOLED 466x466, driver CO5300 por QSPI
#define LCD_SDIO0 4
#define LCD_SDIO1 5
#define LCD_SDIO2 6
#define LCD_SDIO3 7
#define LCD_SCLK 38
#define LCD_CS 12
#ifdef BOARD_175C
#define LCD_RESET 1
#else
#define LCD_RESET 39
#endif
#define LCD_WIDTH 466
#define LCD_HEIGHT 466

// Táctil capacitivo CST9217 por I2C
#define IIC_SDA 15
#define IIC_SCL 14
#define TP_INT 11
#ifdef BOARD_175C
#define TP_RESET 2
#else
#define TP_RESET 40
#endif

// Audio ES8311. NOTA: el MCLK real es GPIO42 (verificado en placa con el
// proyecto PlaneRadar2.0); el 16 que figuraba era erroneo. Aun asi el codec se
// configura con reloj derivado del BCLK, asi que el MCLK apenas importa.
#ifdef BOARD_175C
#define I2S_MCK_IO 16   // 1.75C schematic: I2S_MCLK on GPIO16
#else
#define I2S_MCK_IO 42
#endif
#define I2S_BCK_IO 9
#define I2S_DI_IO 10
#define I2S_WS_IO 45
#define I2S_DO_IO 8
#define PA 46

// Reloj PCF85063 (none on the 1.75C: rtcbat.cpp falls back to the ESP32 clock)
#ifdef BOARD_175C
#define HAS_RTC 0
#else
#define HAS_RTC 1
#endif

// Ranura TF (none on the 1.75C)
#ifdef BOARD_175C
#define HAS_SD 0
#else
#define HAS_SD 1
#endif
// PWR also reaches a GPIO (1.75C only): high while held. With it, a PWR tap
// can sleep the board and the next tap wake it (pwrsleep.h). PWR_SLEEP_MODE:
// 0 none (the tap only darkens the screen), 1 light sleep, 2 deep sleep.
#ifdef BOARD_175C
#define PWR_SENSE_PIN 3
#ifndef PWR_SLEEP_MODE
#define PWR_SLEEP_MODE 1
#endif
#endif
#ifndef PWR_SLEEP_MODE
#define PWR_SLEEP_MODE 0
#endif
// Flash sprite store (spritestore.h): TPZ1 sprites in the `ffat` partition, for
// boards with no SD card. Off on the 1.75, which reads its sprites from SD.
#ifndef HAS_SPRITE_STORE
#define HAS_SPRITE_STORE (!HAS_SD)
#endif
#define SDMMC_CLK 2
#define SDMMC_CMD 1
#define SDMMC_DATA 3
#define SDMMC_CS 41
