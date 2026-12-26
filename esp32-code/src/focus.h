#pragma once
// Autofokus für OV5640-Module mit Fokusmotor.
//
// Die Kamera kann das nur mit einer eigenen Zusatz-Firmware. Hier fährt stattdessen der ESP32
// die Linse durch und nimmt die Stellung mit dem schärfsten Bild. Das dauert etwa eine halbe Sekunde.
#include <Arduino.h>
#include "esp_camera.h"

namespace focus {

void begin(sensor_t* sensor);

// Für jedes Bild aufrufen. Stellt von selbst neu scharf, wenn sich das Motiv geändert hat.
void update(const camera_fb_t* frame);

// Vor einem Foto: startet einen Suchlauf, falls die Schärfe zu diesem Bild nicht mehr passt
void check(const camera_fb_t* frame);

bool searching();

void off();   // Motor stromlos, die Linse geht in Ruhestellung

}
