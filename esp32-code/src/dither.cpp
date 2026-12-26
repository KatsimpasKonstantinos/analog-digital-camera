// Läuft für jedes Vorschaubild über 40000 Pixel, deshalb hier auf Tempo optimieren.
#pragma GCC optimize("O3")

#include "dither.h"

namespace {

// Farbcodes des Display-Controllers
enum : unsigned { BLACK = 0, WHITE = 1, YELLOW = 2, RED = 3 };

// Gerechnet wird in 1/16 Helligkeitsstufen, damit kleine Fehler nicht wegfallen, und um die
// Mitte zentriert: -HALF ist aus, +HALF ist voll. Die nächste Farbe ergibt sich so ohne Multiplikation.
constexpr int ONE  = 16;
constexpr int HALF = 255 * ONE / 2;

// Blau oder Grün kann das E-Paper nicht mischen. Ohne Grenze würde sich der Fehler dort
// immer weiter aufschaukeln und ins restliche Bild ziehen.
constexpr int LIMIT = HALF + 128 * ONE;

// Vorsprung für die Farbe, die ein Punkt im vorigen Vorschaubild hatte. Mehr macht das Bild noch
// ruhiger, lässt aber Bewegungen rau aussehen.
constexpr int HOLD = 1000;

struct Rgb { int16_t r, g, b; };

struct Job {
    int16_t level5[32], level6[64];   // RGB565 -> Helligkeit, einmal pro Bild vorberechnet
    int strength;                     // 0..256
    int redBias, yellowBias;
    int hold;
    Rgb errors[IMAGE_SIZE + 2];       // Fehler aus der Zeile darüber, mit je einem Pixel Rand
};

inline int limit(int value) {
    return value < -LIMIT ? -LIMIT : value > LIMIT ? LIMIT : value;
}

// Dithern nach "Sierra Lite": Vom Fehler eines Pixels geht die Hälfte an das nächste, je ein Viertel
// an die zwei darunter. Das Ergebnis ist so gut wie Floyd-Steinberg, die Rechnung viel kürzer.
//
// STEP: 1 = Zeile von links nach rechts, -1 = von rechts nach links
// FULL: true bei 100 % Dithering, das spart die Multiplikationen
template <int STEP, bool FULL>
void ditherRow(Job& job, const uint16_t* source, uint8_t* target, const uint8_t* previous) {
    constexpr int FIRST = STEP > 0 ? 0 : IMAGE_SIZE - 1;
    source += FIRST;
    target += FIRST / 4;
    previous += FIRST / 4;
    Rgb* error = job.errors + 1 + FIRST;
    int lastR = 0, lastG = 0, lastB = 0;   // Fehler des vorigen Pixels

    for (int block = IMAGE_SIZE / 4; block > 0; block--) {
        unsigned packed = 0;
        unsigned held = *previous;
        previous += STEP;
        for (int i = 0; i < 4; i++, source += STEP, error += STEP) {
            const unsigned pixel = *source;   // Bytes sind vertauscht: gggbbbbb rrrrrggg
            int r = limit(job.level5[pixel >> 3 & 31]                      + error->r + (lastR >> 1));
            int g = limit(job.level6[(pixel & 7) << 3 | (pixel >> 13 & 7)] + error->g + (lastG >> 1));
            int b = limit(job.level5[pixel >> 8 & 31]                      + error->b + (lastB >> 1));

            // Nähe zu jeder Farbe
            int black  = 0;
            int white  = r + g + b;
            int red    = r + job.redBias;
            int yellow = r + g + job.yellowBias;

            unsigned before;
            if (STEP > 0) { before = held >> 6 & 3; held <<= 2; }
            else          { before = held & 3;      held >>= 2; }
            if (before == BLACK)      black  += job.hold;
            else if (before == WHITE) white  += job.hold;
            else if (before == RED)   red    += job.hold;
            else                      yellow += job.hold;

            // Farbe wählen und gleich den Fehler dazu ausrechnen
            unsigned color;
            if (white > black && white >= red && white >= yellow) { color = WHITE;  r -= HALF; g -= HALF; b -= HALF; }
            else if (yellow > black && yellow > red)              { color = YELLOW; r -= HALF; g -= HALF; b += HALF; }
            else if (red > black)                                 { color = RED;    r -= HALF; g += HALF; b += HALF; }
            else                                                  { color = BLACK;  r += HALF; g += HALF; b += HALF; }

            if (STEP > 0) packed = packed << 2 | color;
            else          packed = packed >> 2 | color << 6;

            if (!FULL) {
                r = r * job.strength >> 8;
                g = g * job.strength >> 8;
                b = b * job.strength >> 8;
            }
            Rgb& behind = error[-STEP];
            behind.r = (lastR + r) >> 2;
            behind.g = (lastG + g) >> 2;
            behind.b = (lastB + b) >> 2;
            lastR = r;
            lastG = g;
            lastB = b;
        }
        *target = packed;
        target += STEP;
    }
    Rgb& behind = error[-STEP];
    behind.r = lastR >> 2;
    behind.g = lastG >> 2;
    behind.b = lastB >> 2;
}

// Abwechselnd nach rechts und links laufen, das vermeidet Streifenmuster.
template <bool FULL>
void ditherRows(Job& job, const uint16_t* source, uint8_t* out, const uint8_t* previous) {
    for (int y = 0; y < IMAGE_SIZE; y++) {
        if (y & 1) ditherRow<-1, FULL>(job, source, out, previous);
        else       ditherRow<1, FULL>(job, source, out, previous);
        source   += CAMERA_WIDTH;
        out      += IMAGE_SIZE / 4;
        previous += IMAGE_SIZE / 4;
    }
}

}

void ditherImage(const uint8_t* rgb565, const ImageSettings& s, uint8_t* out, const uint8_t* previous) {
    Job job = {};
    job.hold       = previous ? HOLD : 0;
    if (!previous) previous = out;   // wird gelesen, zählt mit hold = 0 aber nicht
    job.strength   = s.dither * 256 / 100;
    job.redBias    = s.red * 50 * ONE / 510;
    job.yellowBias = s.yellow * 50 * ONE / 510;
    for (int i = 0; i < 32; i++) job.level5[i] = ((i << 3 | i >> 2) + s.bright) * ONE - HALF;
    for (int i = 0; i < 64; i++) job.level6[i] = ((i << 2 | i >> 4) + s.bright) * ONE - HALF;

    const uint16_t* source = reinterpret_cast<const uint16_t*>(rgb565) + imageTop(s) * CAMERA_WIDTH + imageLeft(s);
    if (job.strength == 256) ditherRows<true>(job, source, out, previous);
    else                     ditherRows<false>(job, source, out, previous);
}
