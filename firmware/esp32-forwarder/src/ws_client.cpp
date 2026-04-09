#include "ws_client.h"
#include "config.h"

// ── Setup ─────────────────────────────────────────────────────────

void WsClient::begin(const char* host, uint16_t port, const char* path,
                     const char* token, const char* nodeId, bool useSsl) {
    _token  = token;
    _nodeId = nodeId;

    if (useSsl) {
        // NULL CA cert → WiFiClientSecure::setInsecure() — skips all
        // certificate verification.  Works with self-signed certs, reverse
        // proxies (Tailscale/nginx), and avoids the ESP8266/ESP32 TLS
        // pitfalls where missing root CAs cause silent connection failures.
        _ws.beginSslWithCA(host, port, path, /*CA_cert=*/NULL, /*protocol=*/"");
    } else {
        _ws.begin(host, port, path);
    }

    _ws.onEvent([this](WStype_t t, uint8_t* p, size_t l) {
        _onEvent(t, p, l);
    });

    _ws.setReconnectInterval(WS_RECONNECT_INTERVAL_MS);
    _ws.enableHeartbeat(30000, 10000, 2);   // ping every 30 s

    Serial.printf("[WS] Target: %s%s:%u%s\n",
        useSsl ? "wss://" : "ws://", host, port, path);
}

void WsClient::loop() {
    _ws.loop();
}

void WsClient::setMessageCallback(WsMessageCallback cb) {
    _messageCb = cb;
}

// ── Event handler ─────────────────────────────────────────────────

void WsClient::_onEvent(WStype_t type, uint8_t* payload, size_t length) {
    switch (type) {

    case WStype_CONNECTED:
        _connected     = true;
        _authenticated = false;
        Serial.printf("[WS] Connected to %s\n", (const char*)payload);
        _sendAuth();
        break;

    case WStype_DISCONNECTED:
        _connected     = false;
        _authenticated = false;
        Serial.println("[WS] Disconnected");
        break;

    case WStype_TEXT: {
        JsonDocument doc;
        DeserializationError err = deserializeJson(doc, payload, length);
        if (err) {
            Serial.printf("[WS] JSON parse error: %s\n", err.c_str());
            break;
        }

        const char* msgType = doc["type"];
        if (!msgType) break;

        // Handle auth_result internally
        if (strcmp(msgType, "auth_result") == 0) {
            if (doc["success"].as<bool>()) {
                _authenticated = true;
                Serial.println("[WS] Authenticated");
            } else {
                _authenticated = false;
                Serial.println("[WS] Authentication failed");
            }
        }

        // Forward every message to the application callback
        if (_messageCb) _messageCb(msgType, doc);
        break;
    }

    case WStype_PING:
    case WStype_PONG:
        break;

    default:
        break;
    }
}

// ── Auth ──────────────────────────────────────────────────────────

void WsClient::_sendAuth() {
    JsonDocument doc;
    doc["type"]   = "auth";
    doc["token"]  = _token;
    doc["nodeId"] = _nodeId;
    _sendJson(doc);
    Serial.println("[WS] Auth sent");
}

// ── Protocol senders ──────────────────────────────────────────────

void WsClient::sendStatus(bool bleConnected, int battery) {
    JsonDocument doc;
    doc["type"]         = "status";
    doc["bleConnected"] = bleConnected;
    doc["battery"]      = battery;
    _sendJson(doc);
}

void WsClient::sendScanResult(const std::vector<ScanResult>& devices) {
    JsonDocument doc;
    doc["type"] = "scan_result";
    JsonArray arr = doc["devices"].to<JsonArray>();
    for (const auto& d : devices) {
        JsonObject obj = arr.add<JsonObject>();
        obj["address"] = d.address;
        obj["name"]    = d.name;
        obj["rssi"]    = d.rssi;
    }
    _sendJson(doc);
}

void WsClient::sendBattery(int level) {
    JsonDocument doc;
    doc["type"]  = "battery";
    doc["level"] = level;
    _sendJson(doc);
}

void WsClient::sendRssi(int value) {
    JsonDocument doc;
    doc["type"]  = "rssi";
    doc["value"] = value;
    _sendJson(doc);
}

void WsClient::sendCommandResult(int id, bool success) {
    JsonDocument doc;
    doc["type"]    = "command_result";
    doc["id"]      = id;
    doc["success"] = success;
    _sendJson(doc);
}

// ── Internal ──────────────────────────────────────────────────────

void WsClient::_sendJson(JsonDocument& doc) {
    if (!_connected) return;
    String out;
    serializeJson(doc, out);
    _ws.sendTXT(out);
}
