#include "power.h"

#include <WiFi.h>
#include "driver/rtc_io.h"
#include "esp_sleep.h"
#include "button.h"
#include "camera.h"
#include "config.h"
#include "led.h"
#include "settings.h"
#include "web.h"

namespace {

constexpr gpio_num_t WAKE_PIN = static_cast<gpio_num_t>(PIN_BUTTON);

uint32_t lastActivity = 0;

}

namespace power {

void begin() {
    rtc_gpio_deinit(WAKE_PIN);
    button::begin();
    // Der Tastendruck, der die Kamera geweckt hat, soll nicht gleich ein Foto auslösen.
    if (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT0) button::waitForRelease();
    keepAwake();
}

void keepAwake() {
    lastActivity = millis();
}

bool idleTooLong() {
    // Im Deep Sleep verschwindet der USB-Anschluss, dann ließe sich nichts mehr flashen.
    if (Serial.isPlugged()) keepAwake();
    return millis() - lastActivity > AUTO_SLEEP_MS;
}

void deepSleep() {
    Serial.println("Deep Sleep. Aufwecken mit dem Auslöser.");
    settings::save(true);
    web::setMode(Mode::Sleep);   // hält die Vorschau an und sagt der Webseite Bescheid
    led::blink(150, 0, 0);
    button::waitForRelease();    // sonst wacht die Kamera sofort wieder auf
    delay(100);

    {
        camera::Lock lock;
        camera::sleep();
    }
    WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_OFF);

    rtc_gpio_pullup_en(WAKE_PIN);
    rtc_gpio_pulldown_dis(WAKE_PIN);
    esp_sleep_enable_ext0_wakeup(WAKE_PIN, 0);
    Serial.flush();
    esp_deep_sleep_start();
}

}
