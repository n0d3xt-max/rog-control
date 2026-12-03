#pragma once

#include <cstdint>
#include <string>

#include "../../../common/device_ids.h"

namespace rog {

// Direct hidraw driver for ASUS ROG Clavis (0B05:195B / 0B05:19A8) input4 (Usage Page 0xFF00, Usage 0x02).
// Protocol reverse-engineered from AacAudioHal_x64.dll (C_GD90_Protocol):
//   - Aura RGB LED: 64-byte Output Report [0x51, 0x28, 0x00, 0x00, mode, submode, brightness(0..4), 0, 0, R, G, B, ...]
//     followed by Save Report [0x50, 0x55, ...]
//   - Hardware Intelligo AI Noise-Canceling Mic (IGNR): 3-step register mailbox on slave 0xBA (0x80 0x00 0xBA ...)
class ClavisHidLed {
public:
    // Scan /sys/class/hidraw/* for Clavis input4 node
    static std::string findHidrawNode();

    bool setRgb(AuraMode mode, uint8_t r, uint8_t g, uint8_t b, int brightnessPct, bool saveToFlash = true);
    bool setHardwareAnc(bool enabled, int level); // level: 0=low, 1=medium, 2=high

    std::string lastDevicePath() const { return lastPath_; }

private:
    bool writePacket(int fd, const uint8_t pkt64[64], bool waitReply = true);
    bool writeMailboxReg(int fd, uint32_t regAddr, uint32_t value);

    std::string lastPath_;
};

} // namespace rog
