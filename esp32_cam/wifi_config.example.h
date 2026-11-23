#pragma once

// Copy this file to wifi_config.h and enter your 2.4 GHz Wi-Fi credentials.
// wifi_config.h is ignored by Git. Keep credentials out of screenshots/logs.
static const char WIFI_SSID[] = "AirPennNet-Device";
static const char WIFI_PASSWORD[] = "penn1740wifi";

// Capture at startup and every five minutes.
static const uint32_t SNAPSHOT_INTERVAL_MS = 300000UL;
