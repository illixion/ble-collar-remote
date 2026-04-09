#pragma once

/**
 * WebSocket client implementing the forwarder node protocol.
 *
 * Matches the raw WebSocket JSON protocol defined in lib/node-protocol.js.
 * Handles authentication, message formatting, and reconnection.
 */

#include <WebSocketsClient.h>
#include <ArduinoJson.h>
#include <functional>
#include <vector>
#include "ble_client.h"   // ScanResult

/// Callback invoked for every parsed server message.
using WsMessageCallback = std::function<void(const char* type, JsonDocument& doc)>;

class WsClient {
public:
    void begin(const char* host, uint16_t port, const char* path,
               const char* token, const char* nodeId, bool useSsl = false);

    /// Must be called every iteration of loop().
    void loop();

    void setMessageCallback(WsMessageCallback cb);

    bool isConnected()     const { return _connected; }
    bool isAuthenticated() const { return _authenticated; }

    // ── Protocol senders (match lib/node-protocol.js) ─────────────
    void sendStatus(bool bleConnected, int battery);
    void sendScanResult(const std::vector<ScanResult>& devices);
    void sendBattery(int level);
    void sendRssi(int value);
    void sendCommandResult(int id, bool success);

private:
    WebSocketsClient _ws;
    WsMessageCallback _messageCb = nullptr;

    bool   _connected     = false;
    bool   _authenticated = false;
    String _token;
    String _nodeId;

    void _sendAuth();
    void _sendJson(JsonDocument& doc);
    void _onEvent(WStype_t type, uint8_t* payload, size_t length);
};
