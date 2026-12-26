#pragma once
// Eine WS2812B-LED: Blitz und Statusanzeige
#include <Arduino.h>

namespace led {

void begin();
void flash(bool on);
void blink(uint8_t red, uint8_t green, uint8_t blue, int times = 1);

}
