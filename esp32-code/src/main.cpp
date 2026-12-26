// DitherVision 4C: Kamera mit aufsteckbarem Vierfarb-E-Paper
//
// Auslöser oder Webseite -> Foto -> dithern -> E-Paper -> Display abziehen, nächstes aufstecken
//
//   config.h   Pins und feste Werte        dither    Kamerabild -> vier Farben
//   camera     OV5640                      focus     Autofokus
//   web        WLAN, Webseite, Vorschau    epaper    Display ansteuern
//   button     Auslöser                    led       Blitz und Statusanzeige
//   battery    Akkustand                   power     Deep Sleep
//   settings   gespeicherte Bildeinstellungen
//
// Die Webseite selbst liegt in web/ (index.html, style.css, app.js).

#include <Arduino.h>
#include "battery.h"
#include "button.h"
#include "camera.h"
#include "config.h"
#include "dither.h"
#include "epaper.h"
#include "focus.h"
#include "led.h"
#include "power.h"
#include "settings.h"
#include "web.h"

static bool capture(uint8_t* image, bool withFlash) {
    camera::Lock lock;
    if (withFlash) {
        led::flash(true);
        camera::waitForExposure();
    }
    camera_fb_t* picture = camera::takePicture();
    led::flash(false);
    if (!web::viewerConnected()) focus::off();
    if (!picture) return false;
    ditherImage(picture->buf, settings::get(), image);
    camera::release(picture);
    return true;
}

static void takePhoto(bool withFlash) {
    static uint8_t image[IMAGE_BYTES];
    const uint32_t start = millis();

    web::setMode(Mode::Capture);   // hält die Vorschau an
    if (!capture(image, withFlash)) {
        led::blink(150, 0, 0, 3);
        web::setMode(Mode::Live, "nocamera");
        return;
    }
    web::sendPhoto(image);
    Serial.printf("Foto aufgenommen, %u ms nach dem Auslösen\n", millis() - start);

    if (!epaper::connected()) {
        Serial.println("Kein E-Paper erkannt");
        led::blink(150, 0, 0, 3);
        web::setMode(Mode::Live, "nodisplay");
        return;
    }
    web::setMode(Mode::Print);
    epaper::show(image);
    Serial.printf("Foto ist auf dem E-Paper (%u s)\n", epaper::duration() / 1000);
    led::blink(0, 80, 0);          // fertig, das Display darf abgezogen werden
    web::setMode(Mode::Live);
}

void setup() {
    Serial.begin(115200);
    power::begin();
    led::begin();
    led::blink(0, 80, 0);
    settings::begin();
    battery::begin();
    epaper::begin();
    camera::begin();
    web::begin();
    if (!camera::ready()) web::setMode(Mode::Live, "nocamera");
}

void loop() {
    const Press press = button::poll();
    const Command command = web::nextCommand();

    if (press == Press::Long || command == Command::Sleep) power::deepSleep();
    if (press == Press::Short || command == Command::Photo) takePhoto(false);
    if (press == Press::Medium || command == Command::PhotoWithFlash) takePhoto(true);

    if (press != Press::None || command != Command::None || web::viewerConnected()) power::keepAwake();
    if (power::idleTooLong()) power::deepSleep();

    camera::adaptToLight();
    battery::update();
    settings::save();
    delay(5);
}
