#include "clavis_hid_led.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <poll.h>
#include <unistd.h>

namespace fs = std::filesystem;

namespace rog {

std::string ClavisHidLed::findHidrawNode() {
    std::error_code ec;
    for (const auto &entry : fs::directory_iterator("/sys/class/hidraw", ec)) {
        std::string name = entry.path().filename().string();
        if (name.rfind("hidraw", 0) != 0) continue;

        std::ifstream uev(entry.path() / "device/uevent");
        if (!uev.is_open()) continue;
        std::string line;
        bool isClavis = false;
        bool isInput4 = false;
        while (std::getline(uev, line)) {
            if (line.find("00000B05:0000195B") != std::string::npos ||
                line.find("00000B05:000019A8") != std::string::npos) {
                isClavis = true;
            }
            if (line.find("HID_PHYS=") == 0 && line.find("/input4") != std::string::npos) {
                isInput4 = true;
            }
        }
        if (isClavis && isInput4) {
            return "/dev/" + name;
        }
    }
    return {};
}

bool ClavisHidLed::writePacket(int fd, const uint8_t pkt64[64], bool waitReply) {
    // Linux hidraw expects Report ID 0x00 prepended when the device uses unnumbered reports
    uint8_t out[65]{};
    out[0] = 0x00;
    std::memcpy(out + 1, pkt64, 64);

    ssize_t w = write(fd, out, sizeof(out));
    if (w < 64) return false;

    if (waitReply) {
        struct pollfd pfd{};
        pfd.fd = fd;
        pfd.events = POLLIN;
        if (poll(&pfd, 1, 50) > 0 && (pfd.revents & POLLIN)) {
            uint8_t in[65]{};
            (void)read(fd, in, sizeof(in));
        }
    }
    return true;
}

bool ClavisHidLed::setRgb(AuraMode mode, uint8_t r, uint8_t g, uint8_t b, int brightnessPct, bool saveToFlash) {
    std::string node = findHidrawNode();
    if (node.empty()) return false;
    lastPath_ = node;

    int fd = open(node.c_str(), O_RDWR | O_CLOEXEC);
    if (fd < 0) return false;

    brightnessPct = std::clamp(brightnessPct, 0, 100);

    // Map AuraMode to C_GD90_Protocol mode byte (0x51 0x28 ...):
    //   0 = Off, 1 = Static, 2 = Breathing, 3 = Color Cycle, 4 = Strobing/Reactive
    uint8_t modeByte = 1;
    switch (mode) {
        case AuraMode::Off:        modeByte = 0; break;
        case AuraMode::Static:     modeByte = 1; break;
        case AuraMode::Breathing:  modeByte = 2; break;
        case AuraMode::ColorCycle: modeByte = 3; break;
        case AuraMode::Rainbow:    modeByte = 3; break; // Single-LED hardware uses Color Cycle
        case AuraMode::Reactive:   modeByte = 4; break;
    }

    if (brightnessPct == 0) {
        modeByte = 0;
    }

    // Brightness byte is 0..4 in hardware; also scale RGB smoothly for fine brightness steps
    uint8_t hwBright = (modeByte == 0) ? 0 : static_cast<uint8_t>(std::clamp((brightnessPct + 24) / 25, 1, 4));
    double scale = brightnessPct / 100.0;
    uint8_t sr = static_cast<uint8_t>(std::clamp(static_cast<int>(r * scale), 0, 255));
    uint8_t sg = static_cast<uint8_t>(std::clamp(static_cast<int>(g * scale), 0, 255));
    uint8_t sb = static_cast<uint8_t>(std::clamp(static_cast<int>(b * scale), 0, 255));

    // Submode byte (offset 5): 1 for Breathing (2) and Strobing/Reactive (4), 0 otherwise (per AacAudioHal_x64)
    uint8_t submode = (modeByte == 2 || modeByte == 4) ? 0x01 : 0x00;

    uint8_t pkt[64]{};
    pkt[0] = 0x51;
    pkt[1] = 0x28;
    pkt[2] = 0x00;
    pkt[3] = 0x00;
    pkt[4] = modeByte;
    pkt[5] = submode;
    pkt[6] = hwBright;
    pkt[7] = 0x00;
    pkt[8] = 0x00;
    pkt[9] = sr;
    pkt[10] = sg;
    pkt[11] = sb;

    bool ok = writePacket(fd, pkt, true);
    if (ok && saveToFlash) {
        uint8_t savePkt[64]{};
        savePkt[0] = 0x50;
        savePkt[1] = 0x55;
        writePacket(fd, savePkt, true);
    }

    close(fd);
    return ok;
}

bool ClavisHidLed::writeMailboxReg(int fd, uint32_t regAddr, uint32_t value) {
    auto writeRaw32 = [&](uint32_t addr, uint32_t val) -> bool {
        uint8_t pkt[64]{};
        pkt[0] = 0x80;
        pkt[1] = 0x00; // Write
        pkt[2] = 0xBA; // Intelligo slave address
        pkt[3] = 0x00;
        pkt[4] = 0x04;
        pkt[5] = static_cast<uint8_t>((addr >> 24) & 0xFF);
        pkt[6] = static_cast<uint8_t>((addr >> 16) & 0xFF);
        pkt[7] = static_cast<uint8_t>((addr >> 8) & 0xFF);
        pkt[8] = static_cast<uint8_t>(addr & 0xFF);
        pkt[9] = 0x04;
        pkt[10] = static_cast<uint8_t>(val & 0xFF);
        pkt[11] = static_cast<uint8_t>((val >> 8) & 0xFF);
        pkt[12] = static_cast<uint8_t>((val >> 16) & 0xFF);
        pkt[13] = static_cast<uint8_t>((val >> 24) & 0xFF);
        return writePacket(fd, pkt, true);
    };

    if (!writeRaw32(0x2A0C2010u, value)) return false;
    if (!writeRaw32(0x2A0C200Cu, regAddr + 0x20000000u)) return false;
    if (!writeRaw32(0x2A0C2008u, 0x00000001u)) return false;
    return true;
}

bool ClavisHidLed::setHardwareAnc(bool enabled, int level) {
    std::string node = findHidrawNode();
    if (node.empty()) return false;

    int fd = open(node.c_str(), O_RDWR | O_CLOEXEC);
    if (fd < 0) return false;

    bool ok = writeMailboxReg(fd, 0x01000000u, enabled ? 1u : 0u);
    if (ok && enabled) {
        uint32_t hwLevel = static_cast<uint32_t>(std::clamp(level, 0, 2));
        ok = writeMailboxReg(fd, 0x01000014u, hwLevel);
    }
    close(fd);
    return ok;
}

} // namespace rog
