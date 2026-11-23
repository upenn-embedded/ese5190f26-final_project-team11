// Standalone ESP32-CAM periodic JPEG snapshots, assumed AI-Thinker pin layout.
// The camera ribbon plugs into the ESP32-CAM socket. No ATmega/S3 signal link.
// Select "AI Thinker ESP32-CAM" in Arduino IDE, using Espressif's ESP32 core.
//
// Application logic is written for this project. External implementations:
// - WiFi: Espressif/Arduino network stack and station connection management.
// - esp_camera: sensor detection/register setup, SCCB control, XCLK, parallel
//   DVP capture and DMA buffering. This includes external sensor driver C.
// - WebServer: HTTP request parsing, routing and response transmission.
// These are external libraries and must be addressed under the course rules.
// This sketch is not a from-scratch camera or Wi-Fi driver.
//
// Hardware pin facts and API references:
// https://github.com/espressif/arduino-esp32/tree/master/libraries/ESP32/examples/Camera/CameraWebServer
// https://github.com/espressif/esp32-camera
//
// Operation:
// setup camera -> connect Wi-Fi -> capture JPEG -> copy into retained buffer.
// GET / serves a page and GET /latest.jpg serves the last successful snapshot.
// A timer replaces the snapshot every SNAPSHOT_INTERVAL_MS. Failed captures
// leave the previous image available. Snapshot age is shown on the page.
// This is a local HTTP server, without authentication. Use a trusted LAN.
// Remote Blynk access needs a separately chosen reachable image host.
//
// Copy wifi_config.example.h to wifi_config.h before building.

#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <esp_camera.h>
#include <esp_heap_caps.h>
#include <string.h>
#include "wifi_config.h"

static WebServer server(80);
static uint8_t *snapshot_data;
static size_t snapshot_size;
static uint32_t snapshot_time_ms;
static uint32_t last_capture_attempt_ms;
static uint32_t last_wifi_retry_ms;
static uint32_t snapshot_number;
static bool camera_ready;
static bool wifi_was_connected;

static bool camera_init() {
    camera_config_t config = {};
    // AI-Thinker ESP32-CAM wiring. Sensor identity is detected by the driver.
    config.pin_pwdn = 32;
    config.pin_reset = -1;
    config.pin_xclk = 0;
    config.pin_sccb_sda = 26;
    config.pin_sccb_scl = 27;
    config.pin_d0 = 5;
    config.pin_d1 = 18;
    config.pin_d2 = 19;
    config.pin_d3 = 21;
    config.pin_d4 = 36;
    config.pin_d5 = 39;
    config.pin_d6 = 34;
    config.pin_d7 = 35;
    config.pin_vsync = 25;
    config.pin_href = 23;
    config.pin_pclk = 22;
    config.ledc_timer = LEDC_TIMER_0;
    config.ledc_channel = LEDC_CHANNEL_0;
    config.xclk_freq_hz = 20000000;
    config.pixel_format = PIXFORMAT_JPEG;
    config.frame_size = psramFound() ? FRAMESIZE_VGA : FRAMESIZE_QVGA;
    config.jpeg_quality = 14;
    config.fb_count = 1;
    config.fb_location = psramFound() ? CAMERA_FB_IN_PSRAM : CAMERA_FB_IN_DRAM;
    config.grab_mode = CAMERA_GRAB_WHEN_EMPTY;

    const esp_err_t result = esp_camera_init(&config);
    if (result != ESP_OK) {
        Serial.printf("Camera initialization failed: 0x%X. Check ribbon, board selection and power.\n",
                      (unsigned int)result);
        return false;
    }
    const sensor_t *sensor = esp_camera_sensor_get();
    if (sensor != nullptr) {
        Serial.printf("Detected camera sensor PID: 0x%04X\n", sensor->id.PID);
    }
    Serial.println(psramFound() ? "PSRAM found; VGA JPEG." : "No PSRAM; QVGA JPEG.");
    return true;
}

static bool capture_snapshot() {
    // With one framebuffer, discard a queued older frame before requesting
    // the next one. Keep the retained image until its replacement is complete.
    camera_fb_t *frame = esp_camera_fb_get();
    if (frame == nullptr) {
        Serial.println("Frame capture failed; retaining previous snapshot.");
        return false;
    }
    esp_camera_fb_return(frame);
    frame = esp_camera_fb_get();
    if (frame == nullptr) {
        Serial.println("Fresh frame capture failed; retaining previous snapshot.");
        return false;
    }
    if (frame->format != PIXFORMAT_JPEG || frame->len == 0U) {
        esp_camera_fb_return(frame);
        Serial.println("Camera returned an invalid JPEG frame.");
        return false;
    }

    uint8_t *replacement = nullptr;
    if (psramFound()) {
        replacement = static_cast<uint8_t *>(
            heap_caps_malloc(frame->len, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    }
    if (replacement == nullptr) {
        replacement = static_cast<uint8_t *>(malloc(frame->len));
    }
    if (replacement == nullptr) {
        esp_camera_fb_return(frame);
        Serial.println("Snapshot allocation failed; retaining previous snapshot.");
        return false;
    }

    memcpy(replacement, frame->buf, frame->len);
    const size_t replacement_size = frame->len;
    esp_camera_fb_return(frame);

    // HTTP and capture both run on loop(), so no handler can read freed data.
    free(snapshot_data);
    snapshot_data = replacement;
    snapshot_size = replacement_size;
    snapshot_time_ms = millis();
    ++snapshot_number;
    Serial.printf("Snapshot %lu: %u bytes, uptime %lu ms\n",
                  (unsigned long)snapshot_number, (unsigned int)snapshot_size,
                  (unsigned long)snapshot_time_ms);
    return true;
}

static void serve_snapshot() {
    server.sendHeader("Cache-Control", "no-store");
    if (snapshot_data == nullptr) {
        server.send(503, "text/plain", "No snapshot available. Check the serial log.");
        return;
    }
    server.setContentLength(snapshot_size);
    server.send(200, "image/jpeg", "");
    server.sendContent(reinterpret_cast<const char *>(snapshot_data), snapshot_size);
}

static void serve_home() {
    server.sendHeader("Cache-Control", "no-store");
    String page;
    page.reserve(650);
    page += F("<!doctype html><html><head><meta name='viewport' content='width=device-width'>"
              "<meta http-equiv='refresh' content='30'><title>Starter camera</title></head>"
              "<body><h1>Starter camera</h1>");
    if (snapshot_data == nullptr) {
        page += F("<p>No snapshot available. Check the serial log.</p>");
    } else {
        page += F("<p>Snapshot ");
        page += snapshot_number;
        page += F(", age ");
        page += (uint32_t)(millis() - snapshot_time_ms) / 1000UL;
        page += F(" seconds.</p><img style='max-width:100%' alt='Latest starter snapshot' src='/latest.jpg?v=");
        page += snapshot_number;
        page += F("'>");
    }
    page += F("</body></html>");
    server.send(200, "text/html", page);
}

void setup() {
    Serial.begin(115200);
    delay(500);
    Serial.println("Standalone ESP32-CAM snapshots; AI-Thinker layout.");

    if (strcmp(WIFI_SSID, "YOUR_WIFI_NAME") == 0 || WIFI_SSID[0] == '\0') {
        Serial.println("Set your SSID and password in wifi_config.h, then upload again.");
        return;
    }

    camera_ready = camera_init();
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    last_wifi_retry_ms = millis();
    Serial.println("Connecting to 2.4 GHz Wi-Fi...");

    server.on("/", HTTP_GET, serve_home);
    server.on("/latest.jpg", HTTP_GET, serve_snapshot);
    server.onNotFound([]() { server.send(404, "text/plain", "Not found"); });
    server.begin();

    if (camera_ready) {
        last_capture_attempt_ms = millis();
        // Let automatic exposure settle before the startup capture.
        delay(1000);
        capture_snapshot();
    }
}

void loop() {
    if (strcmp(WIFI_SSID, "YOUR_WIFI_NAME") == 0 || WIFI_SSID[0] == '\0') {
        delay(100);
        return;
    }

    const uint32_t now = millis();
    const bool connected = WiFi.status() == WL_CONNECTED;
    if (connected && !wifi_was_connected) {
        Serial.print("Open http://");
        Serial.print(WiFi.localIP());
        Serial.println("/ in a browser on the same network.");
        Serial.print("JPEG URL: http://");
        Serial.print(WiFi.localIP());
        Serial.println("/latest.jpg");
    }
    if (!connected && wifi_was_connected) {
        Serial.println("Wi-Fi disconnected. Reconnecting...");
    }
    wifi_was_connected = connected;

    if (!connected && (uint32_t)(now - last_wifi_retry_ms) >= 15000UL) {
        last_wifi_retry_ms = now;
        WiFi.reconnect();
    }
    if (camera_ready &&
        (uint32_t)(now - last_capture_attempt_ms) >= SNAPSHOT_INTERVAL_MS) {
        last_capture_attempt_ms = now;
        capture_snapshot();
    }
    if (connected) {
        server.handleClient();
    }
    delay(2);
}
