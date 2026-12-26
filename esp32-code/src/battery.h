#pragma once
// Akkustand (3,7-V-Li-Ion) über einen 1:1-Spannungsteiler
#include <Arduino.h>

namespace battery {

void begin();
void update();   // regelmäßig aufrufen, misst alle paar Sekunden neu

// false, wenn kein plausibler Wert vorliegt (siehe WIRING in config.h)
bool read(float& volts, int& percent);

}
