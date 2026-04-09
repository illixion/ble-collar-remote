/**
 * ESP32 BLE Collar Forwarder Node
 *
 * Drop-in replacement for the Node.js forwarder (forwarder.js) that runs
 * natively on an ESP32.  Connects to the central server via WebSocket and
 * relays BLE commands to the collar device.
 *
 * Setup:
 *   1. Edit config.h (WiFi, server URL, token, device module)
 *   2. Build & flash:  pio run -t upload
 *   3. Monitor:        pio device monitor
 */

#include <WiFi.h>
#include "config.h"
#include "ble_client.h"
#include "ws_client.h"

// ── Device modules ────────────────────────────────────────────────
// Include every device module header here.
#include "devices/btt_xg.h"

static BttXgDevice bttXgDevice;
// Add more static instances for new device types here.

static DeviceModule* getDeviceModule() {
    if (strcmp(DEVICE_MODULE, "btt-xg") == 0) return &bttXgDevice;
    // Add new modules here:
    //   if (strcmp(DEVICE_MODULE, "my-device") == 0) return &myDevice;
    return nullptr;
}

// ── Globals ───────────────────────────────────────────────────────

static BleClient* ble = nullptr;
static WsClient   ws;

// Pending BLE request set by the WS message handler and consumed
// in loop() so that blocking BLE operations don't run inside the
// WebSocket event callback.
enum class PendingReq { NONE, SCAN, CONNECT, DISCONNECT, GET_RSSI, GET_BATTERY };
static volatile PendingReq pendingReq          = PendingReq::NONE;
static volatile uint32_t   pendingScanDuration = 10000;

// Deferred battery response (mirrors the 1-second delay in forwarder.js)
static unsigned long batteryResponseAt = 0;

// Periodic status timer
static unsigned long lastStatusMs = 0;

// Track BLE state to detect changes
static bool prevBleConnected = false;

// ── Hex string helpers ────────────────────────────────────────────

static size_t hexToBytes(const char* hex, uint8_t* out, size_t maxLen) {
    if (!hex) return 0;
    size_t hexLen  = strlen(hex);
    size_t byteLen = hexLen / 2;
    if (byteLen > maxLen) byteLen = maxLen;

    for (size_t i = 0; i < byteLen; i++) {
        auto v = [](char c) -> uint8_t {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
            if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
            return 0;
        };
        out[i] = (v(hex[i * 2]) << 4) | v(hex[i * 2 + 1]);
    }
    return byteLen;
}

// ── WebSocket message handler ─────────────────────────────────────

static void onServerMessage(const char* type, JsonDocument& doc) {
    // auth_result is already handled inside WsClient; nothing extra needed.

    if (strcmp(type, "command") == 0) {
        // Fast path: BLE write is <1 ms, safe to run inline.
        int id = doc["id"] | 0;
        const char* hexData = doc["data"];
        uint8_t buf[64];
        size_t  len = hexToBytes(hexData, buf, sizeof(buf));
        bool ok = ble->write(buf, len);
        ws.sendCommandResult(id, ok);
    }
    else if (strcmp(type, "get_battery") == 0) {
        ble->requestBattery();
        batteryResponseAt = millis() + 1000;
    }
    else if (strcmp(type, "get_rssi") == 0) {
        pendingReq = PendingReq::GET_RSSI;
    }
    else if (strcmp(type, "scan") == 0) {
        pendingScanDuration = doc["duration"] | 10000;
        pendingReq = PendingReq::SCAN;
    }
    else if (strcmp(type, "connect") == 0) {
        pendingReq = PendingReq::CONNECT;
    }
    else if (strcmp(type, "disconnect_ble") == 0) {
        pendingReq = PendingReq::DISCONNECT;
    }
}

// ── Process deferred BLE requests ─────────────────────────────────

static void processPendingBleRequest() {
    PendingReq req = pendingReq;
    pendingReq = PendingReq::NONE;

    switch (req) {

    case PendingReq::SCAN: {
        Serial.printf("[Main] Server requested scan (%lu ms)\n",
            (unsigned long)pendingScanDuration);
        auto results = ble->scan(pendingScanDuration);
        ws.sendScanResult(results);
        break;
    }

    case PendingReq::CONNECT:
        Serial.println("[Main] Server requested BLE connect");
        ble->connect();
        ws.sendStatus(ble->isConnected(), ble->getBatteryLevel());
        break;

    case PendingReq::DISCONNECT:
        Serial.println("[Main] Server requested BLE disconnect");
        ble->disconnect();
        ws.sendStatus(ble->isConnected(), ble->getBatteryLevel());
        break;

    case PendingReq::GET_RSSI: {
        int rssi = ble->getRssi();
        if (rssi != 0) ws.sendRssi(rssi);
        break;
    }

    case PendingReq::GET_BATTERY:
        ble->requestBattery();
        batteryResponseAt = millis() + 1000;
        break;

    default:
        break;
    }
}

// ── Status LED ────────────────────────────────────────────────────

static void updateLed() {
#if STATUS_LED_ENABLED
    unsigned long now = millis();

    if (ble->isConnected() && ws.isAuthenticated()) {
        // Solid ON – fully operational
        digitalWrite(STATUS_LED_PIN, HIGH);
    } else if (ws.isConnected()) {
        // Slow blink – server connected, no BLE
        digitalWrite(STATUS_LED_PIN, (now / 500) % 2);
    } else if (WiFi.isConnected()) {
        // Fast blink – WiFi only
        digitalWrite(STATUS_LED_PIN, (now / 125) % 2);
    } else {
        // Off – no WiFi
        digitalWrite(STATUS_LED_PIN, LOW);
    }
#endif
}

// ── Arduino entry points ──────────────────────────────────────────

void setup() {
    Serial.begin(115200);
    delay(200);
    Serial.println();
    Serial.println("=== ESP32 BLE Collar Forwarder ===");

#if STATUS_LED_ENABLED
    pinMode(STATUS_LED_PIN, OUTPUT);
    digitalWrite(STATUS_LED_PIN, LOW);
#endif

    // ── Device module ──
    DeviceModule* dev = getDeviceModule();
    if (!dev) {
        Serial.printf("FATAL: Unknown device module \"%s\"\n", DEVICE_MODULE);
        while (true) delay(1000);
    }
    Serial.printf("[Main] Device module: %s\n", dev->displayName);

    // ── WiFi ──
    Serial.printf("[WiFi] Connecting to %s", WIFI_SSID);
    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    while (WiFi.status() != WL_CONNECTED) {
        delay(500);
        Serial.print(".");
    }
    Serial.printf("\n[WiFi] Connected  IP: %s\n", WiFi.localIP().toString().c_str());

    // ── BLE ──
    ble = new BleClient(dev);
    ble->init();

    // ── WebSocket ──
    ws.begin(SERVER_HOST, SERVER_PORT, SERVER_PATH,
             SERVER_TOKEN, NODE_ID, SERVER_USE_SSL);
    ws.setMessageCallback(onServerMessage);

    Serial.printf("[Main] Node ID: %s\n", NODE_ID);
    Serial.println("[Main] Setup complete");
}

void loop() {
    // ── WiFi reconnect ──
    if (WiFi.status() != WL_CONNECTED) {
        Serial.println("[WiFi] Connection lost, reconnecting...");
        WiFi.reconnect();
        unsigned long start = millis();
        while (WiFi.status() != WL_CONNECTED && millis() - start < 10000) {
            delay(500);
        }
        if (WiFi.status() != WL_CONNECTED) {
            updateLed();
            return;   // retry next loop iteration
        }
        Serial.println("[WiFi] Reconnected");
    }

    // ── WebSocket ──
    ws.loop();

    // ── Deferred BLE requests ──
    if (pendingReq != PendingReq::NONE) {
        processPendingBleRequest();
    }

    // ── Deferred battery response (1-second delay) ──
    if (batteryResponseAt > 0 && millis() >= batteryResponseAt) {
        batteryResponseAt = 0;
        ws.sendBattery(ble->getBatteryLevel());
    }

    // ── Forward battery notification from BLE → server ──
    if (ble->batteryUpdated) {
        ble->batteryUpdated = false;
        ws.sendBattery(ble->getBatteryLevel());
    }

    // ── BLE auto-reconnect timer ──
    ble->update();

    // ── Detect BLE state change → send status ──
    bool nowConnected = ble->isConnected();
    if (nowConnected != prevBleConnected) {
        prevBleConnected = nowConnected;
        if (ws.isAuthenticated()) {
            ws.sendStatus(nowConnected, ble->getBatteryLevel());
        }
    }

    // ── Periodic status (every STATUS_INTERVAL_MS) ──
    if (ws.isAuthenticated() && millis() - lastStatusMs >= STATUS_INTERVAL_MS) {
        lastStatusMs = millis();
        ws.sendStatus(ble->isConnected(), ble->getBatteryLevel());
    }

    // ── LED ──
    updateLed();
}
