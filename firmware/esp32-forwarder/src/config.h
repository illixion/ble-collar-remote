#pragma once

/**
 * ESP32 Forwarder Configuration
 *
 * Edit the values below to match your setup, then flash the firmware.
 * This file mirrors the Node.js config.forwarder.example.json.
 */

// ── WiFi ──────────────────────────────────────────────────────────
#define WIFI_SSID           "your_wifi_ssid"
#define WIFI_PASSWORD       "your_wifi_password"

// ── Central Server ────────────────────────────────────────────────
#define SERVER_HOST         "192.168.1.100"
#define SERVER_PORT         3000
#define SERVER_PATH         "/ws/node"
#define SERVER_TOKEN        "YOUR_SECRET_TOKEN_HERE"
#define SERVER_USE_SSL      false

// ── Node Identity ─────────────────────────────────────────────────
#define NODE_ID             "esp32-forwarder-1"

// ── Device Module ─────────────────────────────────────────────────
// Supported: "btt-xg"  (add new modules in src/devices/)
#define DEVICE_MODULE       "btt-xg"

// BLE MAC address of the collar. Leave empty to discover by
// service UUID / name pattern (recommended for most setups).
#define DEVICE_MAC          ""

// ── BLE Timing ────────────────────────────────────────────────────
#define BLE_RECONNECT_DELAY_MS      5000
#define BLE_SCAN_DURATION_MS        10000
#define BLE_BATTERY_CHECK_MS        (30UL * 60 * 1000)

// ── WebSocket ─────────────────────────────────────────────────────
#define WS_RECONNECT_INTERVAL_MS    5000

// ── Status Reporting ──────────────────────────────────────────────
#define STATUS_INTERVAL_MS          10000

// ── Status LED (GPIO 2 on most ESP32 dev boards) ─────────────────
#define STATUS_LED_PIN              2
#define STATUS_LED_ENABLED          true
