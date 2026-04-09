#pragma once

/**
 * BLE GATT client for the ESP32 forwarder.
 *
 * Wraps NimBLE to provide:
 *   - Device scanning (handoff election + device discovery)
 *   - Connection by MAC address or service UUID / name pattern
 *   - Characteristic write (TX) and notification subscribe (RX)
 *   - RSSI reading and battery request forwarding
 *   - Auto-reconnect on unexpected disconnect
 */

#include <NimBLEDevice.h>
#include <vector>
#include "device.h"

struct ScanResult {
    String address;
    String name;
    int rssi;
};

class BleClient : public NimBLEClientCallbacks {
public:
    explicit BleClient(const DeviceModule* device);

    /// Initialise NimBLE.  Call once in setup().
    void init();

    /// Connect to the collar (by MAC or by scanning).  Blocks briefly.
    /// Sets auto-reconnect = true.
    bool connect();

    /// Disconnect from the collar.  Disables auto-reconnect.
    void disconnect();

    /// True when the TX characteristic is available.
    bool isConnected() const;

    /// Write raw bytes to the TX characteristic (write-without-response).
    bool write(const uint8_t* data, size_t len);

    /// Read RSSI of the active connection.  Returns 0 on failure.
    int getRssi();

    /// Send the device-specific battery request over BLE.
    void requestBattery();

    /// Last known battery level (0-100).
    int getBatteryLevel() const;

    /// Scan for compatible devices and return results (for handoff).
    std::vector<ScanResult> scan(uint32_t durationMs);

    /// Call from loop() to process auto-reconnect timers.
    void update();

    /// Set by the RX notification callback when a battery value arrives.
    volatile bool batteryUpdated = false;

private:
    const DeviceModule* _device;
    NimBLEClient*       _client   = nullptr;

    NimBLERemoteCharacteristic* _txChar = nullptr;

    volatile bool  _connected      = false;
    bool           _autoReconnect  = false;
    unsigned long  _reconnectAt    = 0;
    volatile int   _batteryLevel   = 100;

    // ── Internal helpers ──────────────────────────────────────────
    bool _isTargetDevice(NimBLEAdvertisedDevice& dev) const;
    bool _connectToAddress(NimBLEAddress addr);
    bool _discoverAndSetup();

    // ── NimBLEClientCallbacks ─────────────────────────────────────
    void onConnect(NimBLEClient* pClient) override;
    void onDisconnect(NimBLEClient* pClient) override;

    // ── Static notification callback (NimBLE requires a fn pointer) ─
    static BleClient* _instance;
    static void _notifyCallback(
        NimBLERemoteCharacteristic* pChar,
        uint8_t* pData, size_t length, bool isNotify);
};
