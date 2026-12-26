#pragma once
// Deep Sleep und automatisches Einschlafen
#include <Arduino.h>

namespace power {

void begin();        // nach dem Aufwachen den Auslöser wieder freigeben
void keepAwake();    // bei jeder Bedienung aufrufen
bool idleTooLong();  // Zeit zum Einschlafen? Am USB-Anschluss eines Computers nie.
void deepSleep();    // kehrt nicht zurück, der Auslöser startet die Kamera neu

}
