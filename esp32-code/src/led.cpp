#include "led.h"

#include <Adafruit_NeoPixel.h>
#include "config.h"

namespace {

Adafruit_NeoPixel pixel(1, PIN_LED, NEO_GRB + NEO_KHZ800);

void show(uint8_t red, uint8_t green, uint8_t blue) {
    pixel.setPixelColor(0, red, green, blue);
    pixel.show();
}

}

namespace led {

void begin() {
    pixel.begin();
    show(0, 0, 0);
}

void flash(bool on) {
    const uint8_t level = on ? 255 : 0;
    show(level, level, level);
}

void blink(uint8_t red, uint8_t green, uint8_t blue, int times) {
    for (int i = 0; i < times; i++) {
        if (i) delay(150);
        show(red, green, blue);
        delay(150);
        show(0, 0, 0);
    }
}

}
