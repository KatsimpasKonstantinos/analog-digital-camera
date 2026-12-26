#include "button.h"

#include "config.h"

namespace {

constexpr uint32_t DEBOUNCE_MS = 30;

bool pressed() {
    return digitalRead(PIN_BUTTON) == LOW;
}

}

namespace button {

void begin() {
    pinMode(PIN_BUTTON, INPUT_PULLUP);
}

void waitForRelease() {
    while (pressed()) delay(10);
    delay(DEBOUNCE_MS);
}

Press poll() {
    static bool down = false;
    static uint32_t since = 0;

    const bool now = pressed();
    if (now && !down) {
        down = true;
        since = millis();
        return Press::None;
    }
    if (!down) return Press::None;

    const uint32_t held = millis() - since;
    if (now) return held >= PRESS_SLEEP_MS ? Press::Long : Press::None;

    down = false;
    if (held < DEBOUNCE_MS) return Press::None;
    return held < PRESS_FLASH_MS ? Press::Short : Press::Medium;
}

}
