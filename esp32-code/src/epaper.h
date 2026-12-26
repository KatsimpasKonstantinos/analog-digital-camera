#pragma once
// Aufsteckbares E-Paper: Good Display GDEM0154F51H, 1,54 Zoll, 200 x 200, vier Farben
#include <Arduino.h>

namespace epaper {

void begin();

// Steckt gerade ein Display an der Kamera?
bool connected();

// Bild aus ditherImage() anzeigen. Kehrt erst zurück, wenn das Display fertig ist und
// schläft. Danach darf es abgezogen werden.
void show(const uint8_t* image);

// So lange dauert show() ungefähr
uint32_t duration();

}
