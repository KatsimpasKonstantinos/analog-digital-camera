#include "camera.h"

#include "esp_timer.h"
#include "config.h"
#include "focus.h"

namespace {

constexpr int MAX_GAIN = 31;   // höchste Verstärkung, der Treiber erlaubt sonst nur 15-fach

sensor_t* sensor = nullptr;
SemaphoreHandle_t mutex = nullptr;

void setRegister(int address, int value) {
    sensor->set_reg(sensor, address, 0xff, value);
}

void setRegister16(int address, int value) {
    setRegister(address, value >> 8);
    setRegister(address + 1, value & 0xff);
}

void tuneOv5640() {
    // Der Treiber taktet den Sensor bei diesem Format so langsam, dass nur 8 Bilder/s herauskommen.
    // Mit vierfachem Takt sind es 31,6.
    setRegister(0x3036, 32);   // PLL-Multiplikator, vorher 8

    // Dafür bleibt pro Bild weniger Zeit zum Belichten, das gleicht eine höhere Verstärkung aus.
    setRegister16(0x3a18, MAX_GAIN * 16);

    // Lampen am 50-Hz-Netz flackern 100-mal pro Sekunde. Belichtet die Kamera immer ganze Vielfache
    // von 10 ms, sieht man davon nichts. Eine Bildzeile dauert 1 / (31,6 * 984) s.
    constexpr int FRAME_LINES    = 984;
    constexpr int LINES_PER_10MS = 311;
    setRegister16(0x3a08, LINES_PER_10MS);
    setRegister(0x3a0e, FRAME_LINES / LINES_PER_10MS);
    setRegister(0x3c01, 0xb4);   // Netzfrequenz von Hand vorgeben ...
    setRegister(0x3c00, 0x04);   // ... und zwar 50 Hz

    // Für den Nachtmodus (siehe adaptToLight): Belichtung bis zu zwei Bildlängen
    setRegister16(0x3a02, 2 * FRAME_LINES);
    setRegister16(0x3a14, 2 * FRAME_LINES);
    setRegister(0x3a17, 3);
}

// Bild, dessen Aufnahme erst nach diesem Aufruf begonnen hat
camera_fb_t* grabFresh() {
    const int64_t now = esp_timer_get_time();
    camera_fb_t* frame = camera::grab();
    for (int skipped = 0; frame && camera::startOf(frame) < now && skipped < 5; skipped++) {
        camera::release(frame);
        frame = camera::grab();
    }
    return frame;
}

// Mittlere Helligkeit (Grünkanal, 0-63) aus rund 1200 Stichproben
int brightnessOf(const camera_fb_t* frame) {
    int sum = 0, count = 0;
    for (size_t i = 0; i + 1 < frame->len; i += 128, count++) {
        sum += (frame->buf[i] & 7) << 3 | frame->buf[i + 1] >> 5;
    }
    return count ? sum / count : 0;
}

}

namespace camera {

Lock::Lock()  { xSemaphoreTake(mutex, portMAX_DELAY); }
Lock::~Lock() { xSemaphoreGive(mutex); }

bool begin() {
    mutex = xSemaphoreCreateMutex();

    camera_config_t config = {};   // wichtig: alles auf 0, sonst stehen Zufallswerte in ungenutzten Feldern
    config.ledc_channel = LEDC_CHANNEL_0;
    config.ledc_timer   = LEDC_TIMER_0;
    // Feste Verdrahtung auf dem XIAO ESP32S3 Sense
    config.pin_d0 = 15;
    config.pin_d1 = 17;
    config.pin_d2 = 18;
    config.pin_d3 = 16;
    config.pin_d4 = 14;
    config.pin_d5 = 12;
    config.pin_d6 = 11;
    config.pin_d7 = 48;
    config.pin_xclk     = 10;
    config.pin_pclk     = 13;
    config.pin_vsync    = 38;
    config.pin_href     = 47;
    config.pin_sccb_sda = 40;
    config.pin_sccb_scl = 39;
    config.pin_pwdn     = -1;
    config.pin_reset    = -1;
    // Nicht 16 MHz: Damit schaltet der Treiber auf direkten PSRAM-Zugriff um. Der verliert Daten,
    // sobald nebenher gerechnet und gefunkt wird, und das Bild besteht aus verschobenen Streifen.
    config.xclk_freq_hz = 20000000;
    config.pixel_format = PIXFORMAT_RGB565;
    config.frame_size   = FRAMESIZE_QVGA;   // CAMERA_WIDTH x CAMERA_HEIGHT
    // Drei Puffer: einer wird verarbeitet, einer liegt fertig bereit, einer wird gefüllt.
    config.fb_count     = 3;
    config.fb_location  = CAMERA_FB_IN_PSRAM;
    config.grab_mode    = CAMERA_GRAB_LATEST;

    const esp_err_t error = esp_camera_init(&config);
    if (error != ESP_OK) {
        Serial.printf("Kamera nicht gefunden (Fehler 0x%x). Steckt das Kamerakabel richtig?\n", error);
        return false;
    }
    // Der Treiber muss die Daten rechtzeitig aus dem kleinen DMA-Puffer abholen. Ohne Vorrang kommt
    // sein Task zu spät dran, sobald das WLAN sendet, und Bilder gehen verloren ("EV-VSYNC-OVF").
    TaskHandle_t driver = xTaskGetHandle("cam_task");
    if (driver) vTaskPrioritySet(driver, configMAX_PRIORITIES - 1);

    sensor = esp_camera_sensor_get();
    sensor->set_vflip(sensor, 1);
    sensor->set_hmirror(sensor, 0);
    if (sensor->id.PID == OV5640_PID) tuneOv5640();
    focus::begin(sensor);
    return true;
}

bool ready() {
    return sensor != nullptr;
}

camera_fb_t* grab() {
    return sensor ? esp_camera_fb_get() : nullptr;
}

void release(camera_fb_t* frame) {
    if (frame) esp_camera_fb_return(frame);
}

camera_fb_t* takePicture() {
    const uint32_t start = millis();
    camera_fb_t* frame = grabFresh();
    focus::check(frame);
    while (frame && focus::searching() && millis() - start < 1500) {
        release(frame);
        frame = grab();
        focus::update(frame);
    }
    return frame;
}

int64_t startOf(const camera_fb_t* frame) {
    return frame->timestamp.tv_sec * 1000000LL + frame->timestamp.tv_usec;
}

void waitForExposure() {
    const uint32_t start = millis();
    int last = -1, calm = 0;
    // Fertig, wenn die Helligkeit nach frühestens 250 ms dreimal hintereinander gleich bleibt.
    while (millis() - start < 1500 && calm < 3) {
        camera_fb_t* frame = grabFresh();
        if (!frame) return;
        const int level = brightnessOf(frame);
        release(frame);
        calm = millis() - start > 250 && abs(level - last) <= 1 ? calm + 1 : 0;
        last = level;
    }
}

void adaptToLight() {
    static uint32_t checkedAt = 0;
    static bool dark = false;
    if (!sensor || sensor->id.PID != OV5640_PID || millis() - checkedAt < 1000) return;
    checkedAt = millis();

    const int gain = ((sensor->get_reg(sensor, 0x350a, 3) << 8) + sensor->get_reg(sensor, 0x350b, 0xff)) / 16;
    if (dark ? gain >= 10 : gain < MAX_GAIN - 3) return;
    dark = !dark;
    sensor->set_reg(sensor, 0x3a00, 0x04, dark ? 0x04 : 0);
    Serial.println(dark ? "Wenig Licht: Kamera belichtet länger" : "Genug Licht: volle Bildrate");
}

void sleep() {
    if (!sensor) return;
    focus::off();
    sensor->set_reg(sensor, 0x3008, 0x40, 0x40);   // OV5640: Software-Standby
    esp_camera_deinit();
    sensor = nullptr;
}

}
