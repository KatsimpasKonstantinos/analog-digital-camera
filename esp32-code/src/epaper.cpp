#include "epaper.h"

#include <SPI.h>
#include <epd4c/GxEPD2_154c_GDEM0154F51H.h>
#include "config.h"

namespace {

GxEPD2_154c_GDEM0154F51H panel(PIN_EPD_CS, PIN_EPD_DC, PIN_EPD_RST, PIN_EPD_BUSY);
uint32_t lastDuration = 12600;   // Erfahrungswert bis zum ersten Foto

}

namespace epaper {

void begin() {
    SPI.begin(PIN_SPI_SCK, PIN_SPI_MISO, PIN_SPI_MOSI);
}

bool connected() {
    // Nach einem Reset meldet das Display seine Bereitschaft mit HIGH auf BUSY.
    // Steckt keins, hält der interne Pulldown die Leitung auf LOW.
    pinMode(PIN_EPD_BUSY, INPUT_PULLDOWN);
    pinMode(PIN_EPD_RST, OUTPUT);
    digitalWrite(PIN_EPD_RST, LOW);
    delay(10);
    digitalWrite(PIN_EPD_RST, HIGH);
    for (uint32_t start = millis(); millis() - start < 300; delay(2)) {
        if (digitalRead(PIN_EPD_BUSY) == HIGH) return true;
    }
    return false;
}

void show(const uint8_t* image) {
    const uint32_t start = millis();
    panel.init(0);
    // Wird das Display mitten im Schreiben abgezogen, zieht der Pullup BUSY auf "fertig".
    // Ohne ihn würde die Bibliothek bis zu 50 Sekunden pro Schritt warten.
    pinMode(PIN_EPD_BUSY, INPUT_PULLUP);
    panel.drawNative(image, nullptr, 0, 0, IMAGE_SIZE, IMAGE_SIZE);
    panel.hibernate();
    lastDuration = millis() - start;
}

uint32_t duration() {
    return lastDuration;
}

}
