#include "ble_client.h"
#include "config.h"

// Singleton for the static notification callback.
BleClient* BleClient::_instance = nullptr;

BleClient::BleClient(const DeviceModule* device)
    : _device(device) {}

// ── Initialisation ────────────────────────────────────────────────

void BleClient::init() {
    NimBLEDevice::init("ESP32-Fwd");
    NimBLEDevice::setMTU(64);

    _client = NimBLEDevice::createClient();
    _client->setClientCallbacks(this, /*deleteCallbacks=*/false);
    _client->setConnectionParams(12, 12, 0, 200);
    _client->setConnectTimeout(10);

    _instance = this;
    Serial.printf("[BLE] Initialised  (device module: %s)\n", _device->displayName);
}

// ── Public API ────────────────────────────────────────────────────

bool BleClient::connect() {
    if (_connected) return true;
    _autoReconnect = true;

    // Direct connect by MAC address
    if (strlen(DEVICE_MAC) > 0) {
        Serial.printf("[BLE] Connecting to MAC %s\n", DEVICE_MAC);
        return _connectToAddress(NimBLEAddress(DEVICE_MAC));
    }

    // Scan for device by service UUID / name pattern
    Serial.println("[BLE] Scanning for target device...");
    NimBLEScan* pScan = NimBLEDevice::getScan();
    pScan->setActiveScan(true);
    pScan->setInterval(100);
    pScan->setWindow(99);

    NimBLEScanResults results = pScan->start(BLE_SCAN_DURATION_MS / 1000);
    for (int i = 0; i < results.getCount(); i++) {
        NimBLEAdvertisedDevice dev = results.getDevice(i);
        if (_isTargetDevice(dev)) {
            Serial.printf("[BLE] Found target: %s (%s)\n",
                dev.getName().c_str(), dev.getAddress().toString().c_str());
            return _connectToAddress(dev.getAddress());
        }
    }

    Serial.println("[BLE] Target device not found");
    return false;
}

void BleClient::disconnect() {
    _autoReconnect = false;
    _reconnectAt = 0;

    if (_client && _client->isConnected()) {
        _client->disconnect();
    }

    _txChar = nullptr;
    _connected = false;
}

bool BleClient::isConnected() const {
    return _connected;
}

bool BleClient::write(const uint8_t* data, size_t len) {
    auto* tx = _txChar;   // local copy (volatile pointer)
    if (!_connected || !tx) return false;

    return tx->writeValue(data, len, /*response=*/false);
}

int BleClient::getRssi() {
    if (!_connected || !_client) return 0;
    return _client->getRssi();
}

void BleClient::requestBattery() {
    uint8_t buf[16];
    size_t n = _device->buildBatteryRequest(buf, sizeof(buf));
    if (n > 0) write(buf, n);
}

int BleClient::getBatteryLevel() const {
    return _batteryLevel;
}

// ── Handoff scan ──────────────────────────────────────────────────

std::vector<ScanResult> BleClient::scan(uint32_t durationMs) {
    std::vector<ScanResult> out;

    NimBLEScan* pScan = NimBLEDevice::getScan();
    pScan->setActiveScan(true);
    pScan->setInterval(100);
    pScan->setWindow(99);

    uint32_t secs = durationMs / 1000;
    if (secs < 1) secs = 1;

    Serial.printf("[BLE] Handoff scan for %lu s\n", (unsigned long)secs);
    NimBLEScanResults results = pScan->start(secs);

    for (int i = 0; i < results.getCount(); i++) {
        NimBLEAdvertisedDevice dev = results.getDevice(i);
        if (_isTargetDevice(dev)) {
            ScanResult r;
            r.address = dev.getAddress().toString().c_str();
            r.name    = dev.getName().c_str();
            r.rssi    = dev.getRSSI();
            out.push_back(r);
        }
    }

    Serial.printf("[BLE] Scan complete, %d compatible device(s)\n", (int)out.size());
    return out;
}

// ── Main-loop tick ────────────────────────────────────────────────

void BleClient::update() {
    if (_autoReconnect && !_connected && _reconnectAt > 0
        && millis() >= _reconnectAt)
    {
        _reconnectAt = 0;
        Serial.println("[BLE] Auto-reconnecting...");
        connect();   // blocks briefly
    }
}

// ── Internal helpers ──────────────────────────────────────────────

bool BleClient::_isTargetDevice(NimBLEAdvertisedDevice& dev) const {
    // Match by advertised service UUID
    if (dev.isAdvertisingService(NimBLEUUID(_device->serviceUuid))) return true;

    // Fallback: match by name pattern (case-insensitive substring)
    std::string rawName = dev.getName();
    if (rawName.empty()) return false;

    String name = rawName.c_str();
    name.toLowerCase();

    for (size_t i = 0; i < _device->namePatternCount; i++) {
        String pattern = _device->namePatterns[i];
        pattern.toLowerCase();
        if (name.indexOf(pattern) >= 0) return true;
    }

    return false;
}

bool BleClient::_connectToAddress(NimBLEAddress addr) {
    Serial.printf("[BLE] Connecting to %s ...\n", addr.toString().c_str());

    if (!_client->connect(addr)) {
        Serial.println("[BLE] Connection failed");
        if (_autoReconnect) {
            _reconnectAt = millis() + BLE_RECONNECT_DELAY_MS;
        }
        return false;
    }

    return _discoverAndSetup();
}

bool BleClient::_discoverAndSetup() {
    NimBLEUUID svcUuid(_device->serviceUuid);
    NimBLEUUID txUuid(_device->txCharUuid);
    NimBLEUUID rxUuid(_device->rxCharUuid);

    NimBLERemoteService* svc = _client->getService(svcUuid);
    if (!svc) {
        Serial.println("[BLE] Service not found on device");
        _client->disconnect();
        return false;
    }

    // TX characteristic – used for sending commands
    _txChar = svc->getCharacteristic(txUuid);
    if (!_txChar) {
        Serial.println("[BLE] TX characteristic not found");
        _client->disconnect();
        return false;
    }

    // RX characteristic – subscribe for notifications (battery etc.)
    NimBLERemoteCharacteristic* rxChar = svc->getCharacteristic(rxUuid);
    if (rxChar && rxChar->canNotify()) {
        rxChar->subscribe(/*notifications=*/true, _notifyCallback);
        Serial.println("[BLE] Subscribed to RX notifications");
    }

    _connected = true;
    Serial.println("[BLE] Device ready for commands");

    // Request initial battery level
    requestBattery();
    return true;
}

// ── NimBLEClientCallbacks ─────────────────────────────────────────

void BleClient::onConnect(NimBLEClient* /*pClient*/) {
    Serial.println("[BLE] onConnect");
}

void BleClient::onDisconnect(NimBLEClient* /*pClient*/) {
    Serial.println("[BLE] onDisconnect");
    _txChar    = nullptr;
    _connected = false;

    if (_autoReconnect) {
        _reconnectAt = millis() + BLE_RECONNECT_DELAY_MS;
        Serial.printf("[BLE] Will reconnect in %d ms\n", BLE_RECONNECT_DELAY_MS);
    }
}

// ── Static notification callback ──────────────────────────────────

void BleClient::_notifyCallback(
    NimBLERemoteCharacteristic* /*pChar*/,
    uint8_t* pData, size_t length, bool /*isNotify*/)
{
    if (!_instance || !_instance->_device) return;

    int level = _instance->_device->parseNotification(pData, length);
    if (level >= 0) {
        _instance->_batteryLevel  = level;
        _instance->batteryUpdated = true;
        Serial.printf("[BLE] Battery notification: %d%%\n", level);
    }
}
