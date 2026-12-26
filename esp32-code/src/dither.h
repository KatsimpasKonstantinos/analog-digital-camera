#pragma once
// Macht aus dem Kamerabild ein Bild in den vier Farben des E-Papers.
#include <Arduino.h>
#include "config.h"
#include "settings.h"

// Linke obere Ecke des Bildausschnitts im Kamerabild
inline int imageLeft(const ImageSettings& s) { return (CAMERA_WIDTH - IMAGE_SIZE) * s.x / 100; }
inline int imageTop(const ImageSettings& s)  { return (CAMERA_HEIGHT - IMAGE_SIZE) * s.y / 100; }

// rgb565: Kamerabild mit CAMERA_WIDTH x CAMERA_HEIGHT Pixeln
// out:    IMAGE_BYTES Bytes, 4 Pixel pro Byte. 0 Schwarz, 1 Weiß, 2 Gelb, 3 Rot.
//         Das ist genau das Format, das der Display-Controller erwartet.
// previous: voriges Bild der Live-Vorschau. Punkte behalten dann ihre Farbe, solange sich das Motiv
//           nicht wirklich ändert. Sonst flimmert das Punktmuster durch das Kamerarauschen.
void ditherImage(const uint8_t* rgb565, const ImageSettings& settings, uint8_t* out,
                 const uint8_t* previous = nullptr);
