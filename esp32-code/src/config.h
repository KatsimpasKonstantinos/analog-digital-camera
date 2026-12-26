#pragma once
// Alle Pins und festen Werte an einer Stelle.
#include <Arduino.h>

// ---------------------------------------------------------------- Verdrahtung
//
// 1 = aktueller Aufbau:     BUSY an D0, Akku-Spannungsteiler an D9
//     Damit ist KEINE Akku-Messung möglich: D9 ist auf dem Sense-Board die MISO-Leitung der
//     SD-Karte und wird dort über 4,7 kOhm auf 3,3 V gezogen. Der Teiler kommt dagegen nicht an.
// 2 = korrigierter Aufbau:  BUSY an D7, Akku-Spannungsteiler (2 x 220 kOhm) an D0
#define WIRING 1

#if WIRING == 1
constexpr int PIN_EPD_BUSY = D0;
constexpr int PIN_BATTERY  = D9;
#else
constexpr int PIN_EPD_BUSY = D7;
constexpr int PIN_BATTERY  = D0;
#endif

constexpr int PIN_EPD_RST  = D1;
constexpr int PIN_EPD_DC   = D2;
constexpr int PIN_EPD_CS   = D3;
constexpr int PIN_BUTTON   = D4;   // muss ein RTC-Pin sein (GPIO 0-21), weckt aus dem Deep Sleep
constexpr int PIN_LED      = D5;   // WS2812B
constexpr int PIN_SPI_SCK  = D8;
constexpr int PIN_SPI_MISO = D9;   // braucht nur die SD-Karte
constexpr int PIN_SPI_MOSI = D10;

// ---------------------------------------------------------------- WLAN

constexpr char WIFI_NAME[]     = "ESP32-CAM";
constexpr char WIFI_PASSWORD[] = "";   // leer = offenes WLAN, sonst mindestens 8 Zeichen
constexpr int  WIFI_CHANNEL    = 11;   // bei Rucklern 1 oder 6 probieren
static_assert(sizeof(WIFI_PASSWORD) == 1 || sizeof(WIFI_PASSWORD) >= 9, "WLAN-Passwort: mindestens 8 Zeichen");

// ---------------------------------------------------------------- Bild

constexpr int    CAMERA_WIDTH  = 320;
constexpr int    CAMERA_HEIGHT = 240;
constexpr int    IMAGE_SIZE    = 200;                           // E-Paper: 200 x 200 Pixel
constexpr size_t IMAGE_BYTES   = IMAGE_SIZE * IMAGE_SIZE / 4;   // 2 Bit pro Pixel

// ---------------------------------------------------------------- Bedienung

constexpr uint32_t PRESS_FLASH_MS = 500;             // ab hier gedrückt: Foto mit Blitz
constexpr uint32_t PRESS_SLEEP_MS = 2500;            // ab hier gedrückt: Deep Sleep
constexpr uint32_t AUTO_SLEEP_MS  = 5 * 60 * 1000;   // ohne Bedienung und ohne offene Webseite
