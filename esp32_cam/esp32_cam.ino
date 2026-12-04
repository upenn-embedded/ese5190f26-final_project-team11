<<<<<<< Updated upstream
// ESP32-CAM manual JPEG snapshots, shown in the Blynk mobile app (AI-Thinker layout).
=======
// ESP32-CAM JPEG snapshots, shown in the Blynk mobile app (AI-Thinker layout).
// A photo is taken only when a feeding alert fires or the V1 button is pressed.
>>>>>>> Stashed changes
// The ESP32 serves /latest.jpg on the local network. After each capture it tells
// Blynk the image URL, and the Blynk Image Gallery widget (V0) loads it.
// The phone must be on the SAME Wi-Fi network as the camera.
//
// Blynk setup:
//   V0 = String datastream  -> Image Gallery widget (mobile app)
//   V1 = Integer datastream (0-1) -> Button widget, Push mode ("take photo now")
<<<<<<< Updated upstream
=======
//   V2 = String datastream -> Terminal widget with Input Line enabled
//   Event "time_to_feed" (Template > Events) with notifications enabled.
//
// Feeding alerts from the ATmega328PB:
//   ATmega PD7 -> 10k -> ESP32 GPIO 13, and 20k from GPIO 13 -> GND.
//   (The divider turns the 5 V pulse into about 3.3 V and holds the pin LOW
//   while the ATmega resets.) ATmega GND -> ESP32 GND.
//   The ATmega sends a ~1 s HIGH pulse when the starter becomes STARVING and
//   again every hour until it is fed. Each pulse = one Blynk notification and
//   one photo. A pulse that arrives while Blynk is offline is sent on reconnect.
//   Photos load in the app only when the phone is on the camera's Wi-Fi.
>>>>>>> Stashed changes
//
// External libraries: WiFi, esp_camera, WebServer (Espressif), Blynk.
// Select "AI Thinker ESP32-CAM" in Arduino IDE. Install the "Blynk" library.

#include <Arduino.h>
#include "wifi_config.h"        // must come before the Blynk include (defines BLYNK_*)
#include <WiFi.h>
#include <WebServer.h>
#include <BlynkSimpleEsp32.h>
#include <esp_camera.h>
#include <esp_heap_caps.h>
#include <string.h>



#define FEED_TRIGGER_PIN 13        // From ATmega PD7, through the resistor divider.
#define FEED_ALERT_EVENT "time_to_feed"   // Must match the Blynk event code.
#define FEED_ALERT_MESSAGE "Your starter is hungry - time to feed!"

// Set by the interrupt when the ATmega's pulse starts; cleared once the alert
// has been sent. The interrupt catches the pulse even while loop() is busy.
static volatile bool feed_alert_due;

static WebServer server(80);
static uint8_t *snapshot_data;
static size_t snapshot_size;
static uint32_t snapshot_time_ms;
static uint32_t last_wifi_retry_ms;
static uint32_t snapshot_number;
static bool camera_ready;
static bool wifi_was_connected;

static bool camera_init() {
    camera_config_t config = {};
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

// Tell the Blynk app where the newest photo is. The ?v= number changes with every
// photo, so the app treats it as a new image instead of showing a cached old one.
static void push_url_to_blynk() {
    if (snapshot_data == nullptr || !Blynk.connected()) {
        return;
    }
    String url = "http://" + WiFi.localIP().toString() + "/latest.jpg?v=" + String(snapshot_number);
    Blynk.setProperty(V0, "urls", url.c_str());
    Blynk.virtualWrite(V0, 0);   // ← add: show image #0 (the first and only URL)
    Serial.print("Sent to Blynk: ");
    Serial.println(url);
}

static bool capture_snapshot() {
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

    free(snapshot_data);
    snapshot_data = replacement;
    snapshot_size = replacement_size;
    snapshot_time_ms = millis();
    ++snapshot_number;
    Serial.printf("Snapshot %lu: %u bytes, uptime %lu ms\n",
                  (unsigned long)snapshot_number, (unsigned int)snapshot_size,
                  (unsigned long)snapshot_time_ms);

    push_url_to_blynk();
    return true;
}

// Runs every time the board (re)connects to Blynk: show the current photo right away.
BLYNK_CONNECTED() {
    Serial.println("Connected to Blynk.");
    push_url_to_blynk();
}

// V1 button in the app: take a photo now.
BLYNK_WRITE(V1) {
    if (param.asInt() == 1 && camera_ready) {
        capture_snapshot();
    }
}

<<<<<<< Updated upstream
=======
// V2 Terminal input: local dough-mixing time followed by recipe starter grams.
BLYNK_WRITE(V2) {
    FeedingPlan plan;
    const char *error = make_feeding_plan(param.asStr(), time(nullptr), plan);
    if (error != nullptr) {
        Blynk.virtualWrite(V2, error);
        return;
    }

    struct tm feed_local;
    char feed_date[32];
    if (localtime_r(&plan.feed_at, &feed_local) == nullptr ||
        strftime(feed_date, sizeof(feed_date), "%Y-%m-%d %H:%M %Z", &feed_local) == 0) {
        Blynk.virtualWrite(V2, "Could not display the feed time.");
        return;
    }

    const unsigned part = plan.grams_per_ingredient;
    char result[240];
    snprintf(result, sizeof(result),
             "Feed %s\nKeep %u g starter. Add %u g water + %u g flour.\n"
             "Use %u g when doubled and bubbly. About %u g left.\n"
             "Peak estimate: 5 h at 78 F (26 C).",
             feed_date, part, part, part, plan.recipe_grams,
             3 * part - plan.recipe_grams);
    Blynk.virtualWrite(V2, result);
}

// Runs the moment GPIO 13 goes LOW -> HIGH (start of the ATmega's pulse).
static void IRAM_ATTR on_feed_pulse() {
    feed_alert_due = true;
}

// Sends the notification and a photo for a received pulse. If Blynk is not
// connected yet, the alert stays due and is sent once it reconnects.
// The ATmega decides when to pulse (STARVING, then hourly until fed).
static void update_feed_alert() {
    if (!feed_alert_due || !Blynk.connected()) {
        return;
    }
    feed_alert_due = false;
    Blynk.logEvent(FEED_ALERT_EVENT, FEED_ALERT_MESSAGE);
    Serial.println("Feeding pulse received; alert sent to Blynk.");
    if (camera_ready) {
        capture_snapshot();
    }
}

>>>>>>> Stashed changes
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
        page += F(" seconds.</p><img style='max-width:100%' alt='Latest snapshot' src='/latest.jpg?v=");
        page += snapshot_number;
        page += F("'>");
    }
    page += F("</body></html>");
    server.send(200, "text/html", page);
}

void setup() {
    Serial.begin(115200);
    delay(500);
    Serial.println("ESP32-CAM snapshots + Blynk; AI-Thinker layout.");

    if (strcmp(WIFI_SSID, "YOUR_WIFI_NAME") == 0 || WIFI_SSID[0] == '\0') {
        Serial.println("Set your SSID and password in wifi_config.h, then upload again.");
        return;
    }

    camera_ready = camera_init();
    pinMode(FEED_TRIGGER_PIN, INPUT_PULLDOWN);   // LOW unless the ATmega pulses.
    attachInterrupt(digitalPinToInterrupt(FEED_TRIGGER_PIN), on_feed_pulse, RISING);
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    last_wifi_retry_ms = millis();
    Serial.println("Connecting to 2.4 GHz Wi-Fi...");

    Blynk.config(BLYNK_AUTH_TOKEN);   // non-blocking; Blynk.run() connects once Wi-Fi is up

    server.on("/", HTTP_GET, serve_home);
    server.on("/latest.jpg", HTTP_GET, serve_snapshot);
    server.onNotFound([]() { server.send(404, "text/plain", "Not found"); });
    server.begin();
<<<<<<< Updated upstream

=======
>>>>>>> Stashed changes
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
    }
    if (!connected && wifi_was_connected) {
        Serial.println("Wi-Fi disconnected. Reconnecting...");
    }
    wifi_was_connected = connected;

    if (!connected && (uint32_t)(now - last_wifi_retry_ms) >= 15000UL) {
        last_wifi_retry_ms = now;
        Serial.printf("WiFi status: %d\n", WiFi.status());
        WiFi.reconnect();
    }
<<<<<<< Updated upstream
    if (!connected && (uint32_t)(now - last_wifi_retry_ms) >= 15000UL) {
    last_wifi_retry_ms = now;
    Serial.printf("WiFi status: %d\n", WiFi.status());   // ← add this
    WiFi.reconnect();
    }
=======
>>>>>>> Stashed changes
    if (connected) {
        Blynk.run();
        update_feed_alert();
        server.handleClient();
    }
    delay(2);
}