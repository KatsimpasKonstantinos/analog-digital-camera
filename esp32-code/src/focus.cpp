#include "focus.h"

#include "camera.h"
#include "config.h"
#include "dither.h"
#include "settings.h"

namespace {

// Linsenstellung: 0 = Ruhelage (fern) bis 1023 (nah)
constexpr int STEP_SIZE = 140;
constexpr int STEPS     = 8;

constexpr int64_t SETTLE_US = 25000;    // so lange schwingt die Linse nach
constexpr int64_t STALE_US  = 500000;   // älter darf die letzte Messung vor einem Foto nicht sein

enum class State { Off, Searching, Arriving, Holding };

sensor_t* sensor = nullptr;
State state = State::Off;
int64_t movedAt = 0;
int64_t checkedAt = 0;

float curve[STEPS];       // Schärfe je Stellung im laufenden Suchlauf
int step = 0;
float reference = 0;      // Schärfe direkt nach dem Scharfstellen
float previous = 0;
int changedFrames = 0;

void moveLens(int position) {
    sensor->set_reg(sensor, 0x3602, 0xff, (position & 15) << 4 | 15);   // 15 = schnellste Bewegung
    sensor->set_reg(sensor, 0x3603, 0xff, position >> 4);
    movedAt = esp_timer_get_time();
}

void search() {
    state = State::Searching;
    step = 0;
    changedFrames = 0;
    moveLens(0);
}

// Kontrast benachbarter Pixel in der Mitte des Bildausschnitts, unabhängig von der Helligkeit
float sharpnessOf(const camera_fb_t* frame) {
    constexpr int SIZE = 96;
    const ImageSettings s = settings::get();
    const int left = imageLeft(s) + (IMAGE_SIZE - SIZE) / 2;
    const int top  = imageTop(s) + (IMAGE_SIZE - SIZE) / 2;

    int contrast = 0, brightness = 0;
    for (int y = 0; y < SIZE; y += 2) {
        const uint8_t* row = frame->buf + ((top + y) * CAMERA_WIDTH + left) * 2;
        auto green = [row](int x) { return (row[2 * x] & 7) << 3 | row[2 * x + 1] >> 5; };
        for (int x = 1; x < SIZE - 1; x++) {
            const int difference = green(x + 1) - green(x - 1);
            contrast += difference * difference;
            brightness += green(x);
        }
    }
    constexpr float COUNT = (SIZE - 2) * SIZE / 2;
    const float mean = brightness / COUNT;
    return 1000 * contrast / COUNT / (mean * mean + 1);
}

bool matchesReference(float sharpness) {
    return sharpness > reference * 0.7f && sharpness < reference * 1.4f;
}

// Scheitelpunkt der Kurve: Parabel durch die beste Stellung und ihre beiden Nachbarn
int bestPosition(int measured) {
    int best = 0;
    for (int i = 1; i < measured; i++) {
        if (curve[i] > curve[best]) best = i;
    }
    if (best == 0 || best == measured - 1) return best * STEP_SIZE;
    const float a = curve[best - 1], b = curve[best], c = curve[best + 1];
    const float bend = a - 2 * b + c;
    const float shift = bend < 0 ? (a - c) / (2 * bend) : 0;
    return (best + shift) * STEP_SIZE;
}

// Ist der Scheitel klar überschritten, spart der Abbruch die restlichen Schritte.
bool pastPeak(int measured) {
    if (measured < 4) return false;
    float best = 0;
    for (int i = 0; i < measured; i++) best = max(best, curve[i]);
    return curve[measured - 1] < best * 0.7f && curve[measured - 2] < best * 0.9f;
}

}

namespace focus {

void begin(sensor_t* camera) {
    sensor = camera->id.PID == OV5640_PID ? camera : nullptr;
}

void update(const camera_fb_t* frame) {
    if (!sensor || !frame) return;
    if (state == State::Off) return search();
    if (camera::startOf(frame) < movedAt + SETTLE_US) return;   // Linse war noch in Bewegung

    const float sharpness = sharpnessOf(frame);
    checkedAt = esp_timer_get_time();

    switch (state) {
        case State::Searching:
            curve[step++] = sharpness;
            if (step == STEPS || pastPeak(step)) {
                moveLens(bestPosition(step));
                state = State::Arriving;
            } else {
                moveLens(step * STEP_SIZE);
            }
            break;

        case State::Arriving:
            reference = sharpness;
            state = State::Holding;
            break;

        default: {
            // Neu suchen, sobald ein anderes Motiv ruhig im Bild steht, nicht während des Schwenks
            const bool steady = fabsf(sharpness - previous) < previous * 0.1f;
            changedFrames = steady && !matchesReference(sharpness) ? changedFrames + 1 : 0;
            if (changedFrames >= 8) search();
        }
    }
    previous = sharpness;
}

void check(const camera_fb_t* frame) {
    if (!sensor || !frame || state == State::Searching || state == State::Arriving) return;
    const bool recent = esp_timer_get_time() - checkedAt < STALE_US;
    if (state == State::Off || !recent || !matchesReference(sharpnessOf(frame))) search();
}

bool searching() {
    return state == State::Searching || state == State::Arriving;
}

void off() {
    if (!sensor || state == State::Off) return;
    moveLens(0);
    sensor->set_reg(sensor, 0x3603, 0xff, 0x80);
    state = State::Off;
}

}
