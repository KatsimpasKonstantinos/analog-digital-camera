#pragma once
// OV5640-Kamera auf dem Sense-Board. Läuft durchgehend, damit Belichtung und Weißabgleich
// beim Auslösen schon stimmen.
#include <Arduino.h>
#include "esp_camera.h"

namespace camera {

// Vorschau und Foto laufen in verschiedenen Tasks. Wer die Kamera benutzt, hält so lange die Sperre.
class Lock {
public:
    Lock();
    ~Lock();
    Lock(const Lock&) = delete;
};

bool begin();
bool ready();

// Neuestes Bild holen. Jedes Bild muss mit release() zurückgegeben werden.
camera_fb_t* grab();
void release(camera_fb_t* frame);

// Foto aufnehmen, nach diesem Aufruf belichtet und scharf gestellt
camera_fb_t* takePicture();

// Beginn der Aufnahme in Mikrosekunden (wie esp_timer_get_time)
int64_t startOf(const camera_fb_t* frame);

// Nach dem Einschalten des Blitzes: warten, bis die Belichtung nachgeregelt ist
void waitForExposure();

// Regelmäßig aufrufen. Bei wenig Licht wird zuerst verstärkt, das hält die Bildrate.
// Nur wenn das nicht reicht, belichtet die Kamera länger (dann etwa 16 statt 31 Bilder/s).
void adaptToLight();

void sleep();

}
