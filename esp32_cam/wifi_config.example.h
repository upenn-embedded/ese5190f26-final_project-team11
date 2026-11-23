#pragma once

// Keep this file out of Git (add wifi_config.h to .gitignore).

// Blynk: copy these three lines from Blynk Console -> your device -> Device Info.
#define BLYNK_TEMPLATE_ID "TMPL2D1L4lA0u"
#define BLYNK_TEMPLATE_NAME "ESP32 Cam"
#define BLYNK_AUTH_TOKEN "GfWEkRy9KwCrT5sBEkmJh3guww9S315w"
#define BLYNK_PRINT Serial

// Wi-Fi (2.4 GHz). Your phone must be on this same network to see the photos.
static const char WIFI_SSID[] = "AirPennNet-Device";
static const char WIFI_PASSWORD[] = "penn1740wifi";

// New photo every 10 seconds (milliseconds).
static const uint32_t SNAPSHOT_INTERVAL_MS = 10000UL;