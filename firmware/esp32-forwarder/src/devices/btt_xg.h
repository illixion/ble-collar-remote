#pragma once

/**
 * Device module for BEITUTU BTT-XG shock collar.
 *
 * Protocol: Nordic UART Service (NUS) over BLE
 * SoC:      Beken BK3633
 *
 * Command format:    [0xAA, 0x07, shock, vibro, sound, 0xBB]
 * Find command:      [0xEE, 0x02, 0xBB]
 * Battery request:   [0xDD, 0xAA, 0xBB]
 * Battery response:  byte[5] when byte[0]==0xAA && byte[1]==0x07
 */

#include "../device.h"

static const char* const BTT_XG_NAME_PATTERNS[] = { "btt_xg_" };

class BttXgDevice : public DeviceModule {
public:
    BttXgDevice() {
        name            = "btt-xg";
        displayName     = "BEITUTU BTT-XG";
        serviceUuid     = "6E400001-B5A3-F393-E0A9-E50E24DCCA9E";
        txCharUuid      = "6E400002-B5A3-F393-E0A9-E50E24DCCA9E";
        rxCharUuid      = "6E400003-B5A3-F393-E0A9-E50E24DCCA9E";
        namePatterns    = BTT_XG_NAME_PATTERNS;
        namePatternCount = 1;
    }

    size_t buildBatteryRequest(uint8_t* buf, size_t maxLen) const override {
        if (maxLen < 3) return 0;
        buf[0] = 0xDD;
        buf[1] = 0xAA;
        buf[2] = 0xBB;
        return 3;
    }

    int parseNotification(const uint8_t* data, size_t len) const override {
        if (len >= 6 && data[0] == 0xAA && data[1] == 0x07) {
            return data[5];   // battery level 0-100
        }
        return -1;
    }
};
