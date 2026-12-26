#include "battery.h"

#include "config.h"

namespace {

constexpr uint32_t INTERVAL_MS = 5000;

volatile float voltage = 0;
uint32_t measuredAt = 0;

float measure() {
    uint32_t sum = 0;
    for (int i = 0; i < 16; i++) sum += analogReadMilliVolts(PIN_BATTERY);
    return sum / 16 * 2 / 1000.0f;   // x2 wegen des Spannungsteilers
}

// Entladekurve eines Li-Ion-Akkus, dazwischen wird linear gerechnet
int percentOf(float v) {
    struct Point { float volts; int percent; };
    static const Point curve[] = {{3.30f, 0}, {3.65f, 20}, {3.85f, 70}, {4.18f, 100}};
    if (v <= curve[0].volts) return 0;
    for (int i = 1; i < 4; i++) {
        const Point& a = curve[i - 1];
        const Point& b = curve[i];
        if (v < b.volts) return a.percent + (v - a.volts) / (b.volts - a.volts) * (b.percent - a.percent);
    }
    return 100;
}

}

namespace battery {

void begin() {
    pinMode(PIN_BATTERY, INPUT);
    voltage = measure();
    measuredAt = millis();
}

void update() {
    if (millis() - measuredAt < INTERVAL_MS) return;
    voltage = measure();
    measuredAt = millis();
}

bool read(float& volts, int& percent) {
    volts = voltage;
    percent = percentOf(volts);
    return volts > 2.5f && volts < 4.5f;   // mehr oder weniger kann ein Li-Ion-Akku nicht haben
}

}
