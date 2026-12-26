#pragma once
// WLAN, Webseite (Dateien in web/) und Live-Vorschau über einen WebSocket
#include <Arduino.h>

enum class Mode { Live, Capture, Print, Sleep };
enum class Command { None, Photo, PhotoWithFlash, Sleep };

namespace web {

void begin();

// Die Vorschau läuft nur im Modus Live.
// problem: "" oder ein Kürzel, zu dem web/app.js den passenden Text anzeigt
void setMode(Mode mode, const char* problem = "");

void sendPhoto(const uint8_t* image);   // Bild aus ditherImage()
Command nextCommand();                  // was auf der Webseite gedrückt wurde
bool viewerConnected();

}
