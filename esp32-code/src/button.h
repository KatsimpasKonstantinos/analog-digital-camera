#pragma once
// Auslöser: kurz = Foto, mittel = Foto mit Blitz, lang = Deep Sleep
#include <Arduino.h>

enum class Press { None, Short, Medium, Long };

namespace button {

void begin();
void waitForRelease();
Press poll();   // regelmäßig aufrufen

}
