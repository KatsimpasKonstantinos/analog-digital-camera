#pragma once
// Bildeinstellungen. Sie bleiben im Flash gespeichert und überleben Deep Sleep und Neustart.
#include <Arduino.h>

struct ImageSettings {
    int bright = 0;     // Helligkeit  -100..100 %
    int red    = 0;     // Rot Bias    -100..100 %
    int yellow = 0;     // Gelb Bias   -100..100 %
    int dither = 100;   // Dithering      0..100 %
    int x      = 50;    // Bildausschnitt 0..100 %
    int y      = 50;
};

namespace settings {

void begin();
ImageSettings get();
bool set(const char* name, int value);   // false, wenn es den Namen nicht gibt
void reset();

// Regelmäßig aufrufen: schreibt Änderungen erst nach kurzer Ruhe, das schont den Flash.
void save(bool immediately = false);

// Hängt {"bright":0,...} an und liefert die Länge.
int toJson(char* out, size_t size);

}
