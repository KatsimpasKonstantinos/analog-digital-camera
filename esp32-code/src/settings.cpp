#include "settings.h"

#include <Preferences.h>

namespace {

constexpr uint32_t SAVE_DELAY_MS = 2000;

struct Field {
    const char* name;
    int min, max;
    int ImageSettings::*value;
};

// Die Namen gelten überall: im Flash, in den Nachrichten an die Webseite und in web/index.html.
constexpr Field FIELDS[] = {
    {"bright", -100, 100, &ImageSettings::bright},
    {"red",    -100, 100, &ImageSettings::red},
    {"yellow", -100, 100, &ImageSettings::yellow},
    {"dither",    0, 100, &ImageSettings::dither},
    {"x",         0, 100, &ImageSettings::x},
    {"y",         0, 100, &ImageSettings::y},
};

// Webserver und Bildverarbeitung greifen aus verschiedenen Tasks zu.
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
ImageSettings current;
bool changed = false;
uint32_t changedAt = 0;

void replace(const ImageSettings& next) {
    portENTER_CRITICAL(&lock);
    current = next;
    changed = true;
    changedAt = millis();
    portEXIT_CRITICAL(&lock);
}

}

namespace settings {

void begin() {
    Preferences flash;
    flash.begin("image", false);
    for (const Field& f : FIELDS) {
        current.*f.value = constrain(flash.getInt(f.name, current.*f.value), f.min, f.max);
    }
    flash.end();
}

ImageSettings get() {
    portENTER_CRITICAL(&lock);
    ImageSettings copy = current;
    portEXIT_CRITICAL(&lock);
    return copy;
}

bool set(const char* name, int value) {
    for (const Field& f : FIELDS) {
        if (strcmp(name, f.name) != 0) continue;
        ImageSettings next = get();
        next.*f.value = constrain(value, f.min, f.max);
        replace(next);
        return true;
    }
    return false;
}

void reset() {
    replace(ImageSettings());
}

void save(bool immediately) {
    if (!changed || (!immediately && millis() - changedAt < SAVE_DELAY_MS)) return;
    changed = false;
    const ImageSettings values = get();
    Preferences flash;
    flash.begin("image", false);
    for (const Field& f : FIELDS) flash.putInt(f.name, values.*f.value);
    flash.end();
}

int toJson(char* out, size_t size) {
    const ImageSettings values = get();
    int length = snprintf(out, size, "{");
    for (const Field& f : FIELDS) {
        length += snprintf(out + length, size - length, "%s\"%s\":%d", length > 1 ? "," : "", f.name, values.*f.value);
    }
    return length + snprintf(out + length, size - length, "}");
}

}
