#include "web.h"

#include <WiFi.h>
#include <esp_http_server.h>
#include <esp_wifi.h>
#include <lwip/sockets.h>
#include "battery.h"
#include "camera.h"
#include "config.h"
#include "dither.h"
#include "epaper.h"
#include "focus.h"
#include "settings.h"

// Die Dateien aus web/ landen beim Bauen in der Firmware (platformio.ini: board_build.embed_txtfiles).
extern const char index_html[] asm("_binary_web_index_html_start");
extern const char style_css[]  asm("_binary_web_style_css_start");
extern const char app_js[]     asm("_binary_web_app_js_start");

namespace {

constexpr int MAX_VIEWERS = 4;
constexpr uint32_t STATE_INTERVAL_MS = 1000;   // gleichzeitig das Lebenszeichen für die Webseite

struct Page { const char* type; const char* content; };
const Page INDEX  = {"text/html", index_html};
const Page STYLE  = {"text/css", style_css};
const Page SCRIPT = {"application/javascript", app_js};

// Bildnachricht an den Browser
enum : uint8_t { PREVIEW = 0, PHOTO = 1 };
struct Frame {
    uint8_t kind;
    uint8_t unused[3];
    uint8_t image[IMAGE_BYTES];
};

httpd_handle_t server = nullptr;
QueueHandle_t commands;

SemaphoreHandle_t sendLock;   // schützt viewers und hält jede Nachricht am Stück
int viewers[MAX_VIEWERS] = {-1, -1, -1, -1};
volatile int viewerCount = 0;

volatile Mode mode = Mode::Live;
const char* volatile problem = "";
volatile uint32_t modeSince = 0;

// ---------------------------------------------------------------- Senden

// Ersetzt die Sendefunktion des Servers: Die verschickt bei einer Funkstörung nur einen Teil
// und meldet trotzdem Erfolg, danach wäre der Datenstrom unlesbar.
int sendAll(httpd_handle_t, int fd, const char* data, size_t length, int flags) {
    size_t sent = 0;
    while (sent < length) {
        const int n = send(fd, data + sent, length - sent, flags);
        if (n <= 0) return HTTPD_SOCK_ERR_FAIL;
        sent += n;
    }
    return sent;
}

void countViewers() {
    int count = 0;
    for (int fd : viewers) count += fd >= 0;
    viewerCount = count;
}

void broadcast(httpd_ws_type_t type, const void* data, size_t length) {
    httpd_ws_frame_t message = {};
    message.type = type;
    message.payload = static_cast<uint8_t*>(const_cast<void*>(data));
    message.len = length;

    xSemaphoreTake(sendLock, portMAX_DELAY);
    for (int& fd : viewers) {
        if (fd < 0 || httpd_ws_send_frame_async(server, fd, &message) == ESP_OK) continue;
        httpd_sess_trigger_close(server, fd);
        fd = -1;
    }
    countViewers();
    xSemaphoreGive(sendLock);
}

const char* nameOf(Mode m) {
    switch (m) {
        case Mode::Capture: return "capture";
        case Mode::Print:   return "print";
        case Mode::Sleep:   return "sleep";
        default:            return "live";
    }
}

void sendState() {
    char values[128];
    settings::toJson(values, sizeof(values));

    char charge[48] = "null";
    float volts;
    int percent;
    if (battery::read(volts, percent)) {
        snprintf(charge, sizeof(charge), "{\"volts\":%.2f,\"percent\":%d}", volts, percent);
    }

    char text[320];
    const int length = snprintf(text, sizeof(text),
        "{\"mode\":\"%s\",\"problem\":\"%s\",\"elapsedMs\":%u,\"printMs\":%u,\"battery\":%s,\"settings\":%s}",
        nameOf(mode), problem, millis() - modeSince, epaper::duration(), charge, values);
    broadcast(HTTPD_WS_TYPE_TEXT, text, length);
}

// ---------------------------------------------------------------- Live-Vorschau
//
// Zwei Tasks auf zwei Kernen: Während ein Bild gesendet wird, entsteht schon das nächste.

Frame frames[2];
Frame* volatile finished;
SemaphoreHandle_t bufferFree;
TaskHandle_t senderTask;

struct { uint32_t frames, cameraUs, ditherUs, sendUs; } stats;

bool makePreview(uint8_t* image, const uint8_t* previous) {
    camera::Lock lock;
    if (mode != Mode::Live) return false;   // inzwischen wurde ausgelöst
    const uint32_t start = micros();
    camera_fb_t* picture = camera::grab();
    if (!picture) return false;
    const uint32_t grabbed = micros();
    focus::update(picture);
    ditherImage(picture->buf, settings::get(), image, previous);
    camera::release(picture);
    stats.cameraUs += grabbed - start;
    stats.ditherUs += micros() - grabbed;
    return true;
}

void previewLoop(void*) {
    int current = 0;
    for (;;) {
        if (!viewerCount) {
            {
                camera::Lock lock;
                focus::off();   // der Fokusmotor braucht sonst dauernd Strom
            }
            while (!viewerCount) delay(20);
        }
        if (!makePreview(frames[current].image, frames[current ^ 1].image)) {
            delay(100);
            continue;
        }

        // Warten, bis das vorige Bild verschickt ist. Dann ist der andere Puffer wieder frei.
        xSemaphoreTake(bufferFree, portMAX_DELAY);
        finished = &frames[current];
        xTaskNotifyGive(senderTask);
        current ^= 1;
    }
}

void printStats() {
    if (stats.frames) {
        Serial.printf("Vorschau: %.1f Bilder/s (auf Kamera warten %u ms, dithern %u ms, senden %u ms)\n",
                      stats.frames / 5.0f, stats.cameraUs / stats.frames / 1000,
                      stats.ditherUs / stats.frames / 1000, stats.sendUs / stats.frames / 1000);
    }
    stats = {};
}

void senderLoop(void*) {
    uint32_t stateSent = 0, statsPrinted = 0;
    for (;;) {
        if (ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(STATE_INTERVAL_MS))) {
            const uint32_t start = micros();
            broadcast(HTTPD_WS_TYPE_BINARY, finished, sizeof(Frame));
            stats.sendUs += micros() - start;
            stats.frames++;
            xSemaphoreGive(bufferFree);
        }
        if (millis() - stateSent >= STATE_INTERVAL_MS) {
            stateSent = millis();
            if (viewerCount) sendState();
        }
        if (millis() - statsPrinted >= 5000) {
            statsPrinted = millis();
            printStats();
        }
    }
}

// ---------------------------------------------------------------- Anfragen vom Browser

esp_err_t handlePage(httpd_req_t* request) {
    const Page* page = static_cast<const Page*>(request->user_ctx);
    httpd_resp_set_type(request, page->type);
    httpd_resp_set_hdr(request, "Cache-Control", "no-cache");
    httpd_resp_set_hdr(request, "Connection", "close");   // gibt die wenigen Sockets schnell wieder frei
    return httpd_resp_send(request, page->content, HTTPD_RESP_USE_STRLEN);
}

void handleMessage(const char* text) {
    char name[16];
    int value;
    if (sscanf(text, "set %15s %d", name, &value) == 2) {
        settings::set(name, value);
        return;
    }
    if (strcmp(text, "reset") == 0) {
        settings::reset();
        sendState();
        return;
    }
    Command command = Command::None;
    if (strcmp(text, "photo") == 0) command = Command::Photo;
    if (strcmp(text, "flash") == 0) command = Command::PhotoWithFlash;
    if (strcmp(text, "sleep") == 0) command = Command::Sleep;
    if (command != Command::None && mode == Mode::Live) xQueueSend(commands, &command, 0);
}

esp_err_t handleSocket(httpd_req_t* request) {
    if (request->method == HTTP_GET) {   // neue Verbindung, der Handshake ist schon erledigt
        const int fd = httpd_req_to_sockfd(request);
        httpd_sess_set_send_override(server, fd, sendAll);
        // Kleine Pakete sofort senden. Sonst wartet das Ende jedes Bildes auf die Bestätigung vom Handy.
        const int on = 1;
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &on, sizeof(on));

        bool added = false;
        xSemaphoreTake(sendLock, portMAX_DELAY);
        for (int& slot : viewers) {
            if (slot >= 0) continue;
            slot = fd;
            added = true;
            break;
        }
        countViewers();
        xSemaphoreGive(sendLock);
        if (!added) return ESP_FAIL;
        sendState();
        return ESP_OK;
    }

    char text[32] = {};
    httpd_ws_frame_t message = {};
    message.payload = reinterpret_cast<uint8_t*>(text);
    const esp_err_t error = httpd_ws_recv_frame(request, &message, sizeof(text) - 1);
    if (error == ESP_OK && message.type == HTTPD_WS_TYPE_TEXT) handleMessage(text);
    return error;
}

void handleClose(httpd_handle_t, int fd) {
    xSemaphoreTake(sendLock, portMAX_DELAY);
    for (int& viewer : viewers) {
        if (viewer == fd) viewer = -1;
    }
    countViewers();
    close(fd);
    xSemaphoreGive(sendLock);
}

void startServer() {
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.core_id = 0;
    config.stack_size = 6144;
    config.lru_purge_enable = true;
    config.send_wait_timeout = 2;
    config.close_fn = handleClose;
    if (httpd_start(&server, &config) != ESP_OK) {
        Serial.println("Webserver startet nicht");
        return;
    }
    const httpd_uri_t routes[] = {
        {"/",          HTTP_GET, handlePage,   const_cast<Page*>(&INDEX),  false, false, nullptr},
        {"/style.css", HTTP_GET, handlePage,   const_cast<Page*>(&STYLE),  false, false, nullptr},
        {"/app.js",    HTTP_GET, handlePage,   const_cast<Page*>(&SCRIPT), false, false, nullptr},
        {"/ws",        HTTP_GET, handleSocket, nullptr,                    true,  false, nullptr},
    };
    for (const httpd_uri_t& route : routes) httpd_register_uri_handler(server, &route);
}

}

namespace web {

void begin() {
    commands = xQueueCreate(4, sizeof(Command));
    sendLock = xSemaphoreCreateMutex();
    bufferFree = xSemaphoreCreateBinary();
    xSemaphoreGive(bufferFree);

    WiFi.mode(WIFI_AP);
    WiFi.softAP(WIFI_NAME, WIFI_PASSWORD, WIFI_CHANNEL);
    WiFi.setSleep(false);
    // Einfache Kanalbreite: Das reicht für die Vorschau zehnmal und stört sich weniger mit anderen WLANs.
    esp_wifi_set_bandwidth(WIFI_IF_AP, WIFI_BW_HT20);
    startServer();

    xTaskCreatePinnedToCore(senderLoop, "sender", 4096, nullptr, 4, &senderTask, 0);
    xTaskCreatePinnedToCore(previewLoop, "preview", 8192, nullptr, 1, nullptr, 1);
    Serial.printf("WLAN \"%s\" läuft: http://%s/\n", WIFI_NAME, WiFi.softAPIP().toString().c_str());
}

void setMode(Mode next, const char* nextProblem) {
    problem = nextProblem;
    modeSince = millis();
    mode = next;
    sendState();
}

void sendPhoto(const uint8_t* image) {
    static Frame photo;
    photo.kind = PHOTO;
    memcpy(photo.image, image, IMAGE_BYTES);
    broadcast(HTTPD_WS_TYPE_BINARY, &photo, sizeof(photo));
}

Command nextCommand() {
    Command command = Command::None;
    xQueueReceive(commands, &command, 0);
    return command;
}

bool viewerConnected() {
    return viewerCount > 0;
}

}
