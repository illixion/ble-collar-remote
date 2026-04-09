#pragma once

/**
 * Abstract device module interface.
 *
 * Mirrors the Node.js device module pattern (devices/*.js). Each concrete
 * implementation provides the BLE UUIDs, battery request builder, and
 * notification parser for a specific collar type.
 *
 * UUIDs are stored as plain strings to avoid constructing NimBLE objects
 * at global-init time (before NimBLEDevice::init()).
 *
 * To add a new device:
 *   1. Create devices/your_device.h implementing this interface
 *   2. Include it in main.cpp
 *   3. Add it to getDeviceModule()
 *   4. Set DEVICE_MODULE in config.h
 */

#include <cstdint>
#include <cstddef>

struct DeviceModule {
    const char* name;
    const char* displayName;

    /// BLE UUIDs as strings (e.g. "6E400001-B5A3-F393-E0A9-E50E24DCCA9E").
    /// Converted to NimBLEUUID at point-of-use after NimBLE is initialised.
    const char* serviceUuid;
    const char* txCharUuid;
    const char* rxCharUuid;

    /// Device name substrings used as fallback when service UUID is missing
    /// from advertisements (null-terminated array).
    const char* const* namePatterns;
    size_t namePatternCount;

    /// Write a battery-request command into buf.
    /// Returns number of bytes written, or 0 if unsupported.
    virtual size_t buildBatteryRequest(uint8_t* buf, size_t maxLen) const = 0;

    /// Parse an RX notification.
    /// Returns battery level 0-100, or -1 if the notification is not battery.
    virtual int parseNotification(const uint8_t* data, size_t len) const = 0;

    virtual ~DeviceModule() = default;
};
