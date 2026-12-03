#pragma once

#include <array>
#include <cstdint>
#include <string>

#include "../../../common/device_ids.h"

namespace rog {

enum class ChakramTransport {
    Disconnected,
    Wired,   // 0B05:1A18 (up to 8000 Hz)
    Rf24,    // 0B05:1A1A (up to 1000 Hz)
    Ble      // 0B05:1A1C (Bluetooth 5.2 LE)
};

inline std::string chakramTransportToString(ChakramTransport t) {
    switch (t) {
        case ChakramTransport::Wired: return "wired";
        case ChakramTransport::Rf24:  return "rf24";
        case ChakramTransport::Ble:   return "ble";
        default:                      return "disconnected";
    }
}

struct ChakramHwSnapshot {
    bool ok = false;
    int activeProfile = 1;       // 1..5
    int activeDpiStage = 1;      // 1..4
    int batteryPct = 100;        // 0..100
    bool charging = false;
    int pollingHz = 1000;
    int debounceMs = 12;
    bool angleSnap = false;
    int angleTune = 0;
    std::array<int, 4> dpiX{400, 800, 1600, 3200};
    std::array<int, 4> dpiY{400, 800, 1600, 3200};
};

// Direct hidraw driver for ASUS ROG Chakram X (0B05:1A18 wired / 0B05:1A1A 2.4G RF / 0B05:1A1C BLE).
// Targets vendor interface input0 (Usage Page 0xFF01, Usage 0x01, 64-byte IN/OUT reports).
class ChakramXHid {
public:
    struct DeviceInfo {
        std::string devnode;
        ChakramTransport transport = ChakramTransport::Disconnected;
        uint16_t pid = 0;
    };

    static DeviceInfo detectDevice();

    ChakramHwSnapshot readSnapshot(const std::string &devnode);
    bool setActiveProfile(const std::string &devnode, int profile1to5);
    bool setDpiStage(const std::string &devnode, int stage0to3, int dpiX, int dpiY);
    bool setPollingRate(const std::string &devnode, int hz, bool wired);
    bool setDebounceMs(const std::string &devnode, int ms);
    bool setAngleSnapping(const std::string &devnode, bool enabled);
    bool setAngleTuning(const std::string &devnode, int degrees);
    bool setLod(const std::string &devnode, bool highLod);
    bool setPower(const std::string &devnode, int sleepMin, int lowBatteryPct);
    bool setLedZone(const std::string &devnode, int zone0to2, AuraMode mode,
                    uint8_t r, uint8_t g, uint8_t b, int brightnessPct, int speedPct);
    bool saveProfile(const std::string &devnode);

private:
    bool xfer(int fd, const uint8_t req64[64], uint8_t resp64[64]);
};

} // namespace rog
