#include "chakram_x_hid.h"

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

ChakramXHid::DeviceInfo ChakramXHid::detectDevice() {
    DeviceInfo best;
    std::error_code ec;
    for (const auto &entry : fs::directory_iterator("/sys/class/hidraw", ec)) {
        std::string name = entry.path().filename().string();
        if (name.rfind("hidraw", 0) != 0) continue;

        std::ifstream uev(entry.path() / "device/uevent");
        if (!uev.is_open()) continue;
        std::string line;
        ChakramTransport tr = ChakramTransport::Disconnected;
        uint16_t pid = 0;
        bool isInput0 = false;

        while (std::getline(uev, line)) {
            if (line.find("00000B05:00001A18") != std::string::npos) {
                tr = ChakramTransport::Wired;
                pid = PID_CHAKRAM_X_WIRED;
            } else if (line.find("00000B05:00001A1A") != std::string::npos) {
                tr = ChakramTransport::Rf24;
                pid = PID_CHAKRAM_X_RF24;
            } else if (line.find("00000B05:00001A1C") != std::string::npos) {
                tr = ChakramTransport::Ble;
                pid = PID_CHAKRAM_X_BLE;
                isInput0 = true; // BLE exposes single HID node
            }
            if (line.find("HID_PHYS=") == 0 && line.find("/input0") != std::string::npos) {
                isInput0 = true;
            }
        }

        if (tr != ChakramTransport::Disconnected && isInput0) {
            // Prefer Wired > RF24 > BLE if multiple interfaces are present
            if (best.transport == ChakramTransport::Disconnected ||
                (tr == ChakramTransport::Wired) ||
                (tr == ChakramTransport::Rf24 && best.transport == ChakramTransport::Ble)) {
                best.devnode = "/dev/" + name;
                best.transport = tr;
                best.pid = pid;
            }
        }
    }
    return best;
}

bool ChakramXHid::xfer(int fd, const uint8_t req64[64], uint8_t resp64[64]) {
    uint8_t out[65]{};
    out[0] = 0x00;
    std::memcpy(out + 1, req64, 64);
    if (write(fd, out, sizeof(out)) < 64) return false;

    struct pollfd pfd{fd, POLLIN, 0};
    if (poll(&pfd, 1, 200) <= 0 || !(pfd.revents & POLLIN)) return false;

    uint8_t in[65]{};
    ssize_t r = read(fd, in, sizeof(in));
    if (r < 64) return false;
    if (resp64) {
        // hidraw may return 64 bytes without report ID or 65 bytes with leading 0x00
        if (r == 65) std::memcpy(resp64, in + 1, 64);
        else std::memcpy(resp64, in, 64);
    }
    return true;
}

ChakramHwSnapshot ChakramXHid::readSnapshot(const std::string &devnode) {
    ChakramHwSnapshot snap;
    if (devnode.empty()) return snap;
    int fd = open(devnode.c_str(), O_RDWR | O_CLOEXEC);
    if (fd < 0) return snap;

    uint8_t req[64]{}, resp[64]{};

    // 1. Version & active profile/DPI stage (12 00)
    req[0] = 0x12; req[1] = 0x00;
    if (xfer(fd, req, resp) && resp[0] == 0x12 && resp[1] == 0x00) {
        snap.ok = true;
        snap.activeProfile = std::clamp(static_cast<int>(resp[10]) + 1, 1, 5);
        snap.activeDpiStage = std::clamp(static_cast<int>(resp[11]) + 1, 1, 4);
    }

    // 2. Battery & charging status (12 07)
    std::memset(req, 0, sizeof(req));
    req[0] = 0x12; req[1] = 0x07;
    if (xfer(fd, req, resp) && resp[0] == 0x12 && resp[1] == 0x07) {
        snap.batteryPct = std::clamp(static_cast<int>(resp[4]), 0, 100);
        snap.charging = (resp[5] != 0);
    }

    // 3. Polling rate & debounce (12 04 00)
    std::memset(req, 0, sizeof(req));
    req[0] = 0x12; req[1] = 0x04; req[2] = 0x00;
    if (xfer(fd, req, resp) && resp[0] == 0x12 && resp[1] == 0x04) {
        static const int kRates[] = {125, 250, 500, 1000, 2000, 4000, 8000};
        int rIdx = std::clamp(static_cast<int>(resp[12]), 0, 6);
        snap.pollingHz = kRates[rIdx];
        snap.debounceMs = std::clamp((static_cast<int>(resp[14]) + 1) * 4, 4, 32);
    }

    // 4. 4 DPI stages with independent X/Y in 50 DPI steps (12 04 02)
    std::memset(req, 0, sizeof(req));
    req[0] = 0x12; req[1] = 0x04; req[2] = 0x02;
    if (xfer(fd, req, resp) && resp[0] == 0x12 && resp[1] == 0x04) {
        for (int i = 0; i < 4; ++i) {
            uint16_t rawX = static_cast<uint16_t>(resp[4 + i * 4] | (resp[5 + i * 4] << 8));
            uint16_t rawY = static_cast<uint16_t>(resp[6 + i * 4] | (resp[7 + i * 4] << 8));
            snap.dpiX[i] = std::clamp((static_cast<int>(rawX) + 1) * 50, 100, 36000);
            snap.dpiY[i] = std::clamp((static_cast<int>(rawY) + 1) * 50, 100, 36000);
        }
    }

    close(fd);
    return snap;
}

bool ChakramXHid::setActiveProfile(const std::string &devnode, int profile1to5) {
    int fd = open(devnode.c_str(), O_RDWR | O_CLOEXEC);
    if (fd < 0) return false;
    uint8_t req[64]{}, resp[64]{};
    req[0] = 0x50;
    req[1] = 0x02;
    req[2] = static_cast<uint8_t>(std::clamp(profile1to5 - 1, 0, 4));
    bool ok = xfer(fd, req, resp);
    close(fd);
    return ok;
}

bool ChakramXHid::setDpiStage(const std::string &devnode, int stage0to3, int dpiX, int dpiY) {
    int fd = open(devnode.c_str(), O_RDWR | O_CLOEXEC);
    if (fd < 0) return false;
    dpiX = std::clamp((dpiX / 50) * 50, 100, 36000);
    dpiY = std::clamp((dpiY / 50) * 50, 100, 36000);
    uint16_t rawX = static_cast<uint16_t>((dpiX / 50) - 1);
    uint16_t rawY = static_cast<uint16_t>((dpiY / 50) - 1);

    uint8_t req[64]{}, resp[64]{};
    req[0] = 0x51;
    req[1] = 0x31;
    req[2] = static_cast<uint8_t>(std::clamp(stage0to3, 0, 3));
    req[3] = 0x00;
    req[4] = static_cast<uint8_t>(rawX & 0xFF);
    req[5] = static_cast<uint8_t>((rawX >> 8) & 0xFF);
    req[6] = static_cast<uint8_t>(rawY & 0xFF);
    req[7] = static_cast<uint8_t>((rawY >> 8) & 0xFF);
    bool ok = xfer(fd, req, resp);
    close(fd);
    return ok;
}

bool ChakramXHid::setPollingRate(const std::string &devnode, int hz, bool wired) {
    if (!wired && hz > 1000) hz = 1000;
    uint8_t code = 3;
    switch (hz) {
        case 125:  code = 0; break;
        case 250:  code = 1; break;
        case 500:  code = 2; break;
        case 1000: code = 3; break;
        case 2000: code = 4; break;
        case 4000: code = 5; break;
        case 8000: code = 6; break;
        default:   return false;
    }
    int fd = open(devnode.c_str(), O_RDWR | O_CLOEXEC);
    if (fd < 0) return false;
    uint8_t req[64]{}, resp[64]{};
    req[0] = 0x51; req[1] = 0x31; req[2] = 0x04; req[3] = 0x00; req[4] = code;
    bool ok = xfer(fd, req, resp);
    close(fd);
    return ok;
}

bool ChakramXHid::setDebounceMs(const std::string &devnode, int ms) {
    int idx = std::clamp((ms / 4) - 1, 0, 7);
    int fd = open(devnode.c_str(), O_RDWR | O_CLOEXEC);
    if (fd < 0) return false;
    uint8_t req[64]{}, resp[64]{};
    req[0] = 0x51; req[1] = 0x31; req[2] = 0x05; req[3] = 0x00; req[4] = static_cast<uint8_t>(idx);
    bool ok = xfer(fd, req, resp);
    close(fd);
    return ok;
}

bool ChakramXHid::setAngleSnapping(const std::string &devnode, bool enabled) {
    int fd = open(devnode.c_str(), O_RDWR | O_CLOEXEC);
    if (fd < 0) return false;
    uint8_t req[64]{}, resp[64]{};
    req[0] = 0x51; req[1] = 0x31; req[2] = 0x06; req[3] = 0x00; req[4] = enabled ? 1 : 0;
    bool ok = xfer(fd, req, resp);
    close(fd);
    return ok;
}

bool ChakramXHid::setAngleTuning(const std::string &devnode, int degrees) {
    int8_t deg = static_cast<int8_t>(std::clamp(degrees, -30, 30));
    int fd = open(devnode.c_str(), O_RDWR | O_CLOEXEC);
    if (fd < 0) return false;
    uint8_t req[64]{}, resp[64]{};
    req[0] = 0x51; req[1] = 0x31; req[2] = 0x07; req[3] = 0x00; req[4] = static_cast<uint8_t>(deg);
    bool ok = xfer(fd, req, resp);
    close(fd);
    return ok;
}

bool ChakramXHid::setLod(const std::string &devnode, bool highLod) {
    // On Chakram X AimPoint, 0x51 0x35 controls full surface calibration (0x00 0xFF 0xFF = factory default);
    // writing partial bytes enables custom calibration with zero threshold and pauses optical tracking.
    // Safely reset to factory surface calibration on "low" (default) without corrupting calibration bytes.
    int fd = open(devnode.c_str(), O_RDWR | O_CLOEXEC);
    if (fd < 0) return false;
    bool ok = true;
    if (!highLod) {
        uint8_t req[64]{}, resp[64]{};
        req[0] = 0x50; req[1] = 0x04; // Restore factory surface calibration
        ok = xfer(fd, req, resp);
    }
    close(fd);
    return ok;
}

bool ChakramXHid::setPower(const std::string &devnode, int sleepMin, int lowBatteryPct) {
    uint8_t sleepCode = 0xFF; // Never
    if (sleepMin == 1) sleepCode = 0x00;
    else if (sleepMin == 2) sleepCode = 0x01;
    else if (sleepMin == 3) sleepCode = 0x02;
    else if (sleepMin == 5) sleepCode = 0x03;
    else if (sleepMin == 10) sleepCode = 0x04;

    int fd = open(devnode.c_str(), O_RDWR | O_CLOEXEC);
    if (fd < 0) return false;
    uint8_t req[64]{}, resp[64]{};
    req[0] = 0x51; req[1] = 0x37; req[2] = 0x00; req[3] = 0x00;
    req[4] = sleepCode;
    req[5] = 0x00;
    req[6] = static_cast<uint8_t>(std::clamp(lowBatteryPct, 10, 50));
    bool ok = xfer(fd, req, resp);
    close(fd);
    return ok;
}

bool ChakramXHid::setLedZone(const std::string &devnode, int zone0to2, AuraMode mode,
                             uint8_t r, uint8_t g, uint8_t b, int brightnessPct, int speedPct) {
    int fd = open(devnode.c_str(), O_RDWR | O_CLOEXEC);
    if (fd < 0) return false;

    uint8_t modeByte = 0; // 0=Static, 1=Breathing, 2=ColorCycle, 3=Rainbow, 4=Reactive, 6=Battery
    uint8_t bright = static_cast<uint8_t>(std::clamp((brightnessPct + 24) / 25, 0, 4));
    switch (mode) {
        case AuraMode::Off:        modeByte = 0; bright = 0; r = g = b = 0; break;
        case AuraMode::Static:     modeByte = 0; break;
        case AuraMode::Breathing:  modeByte = 1; break;
        case AuraMode::ColorCycle: modeByte = 2; break;
        case AuraMode::Rainbow:    modeByte = 3; break;
        case AuraMode::Reactive:   modeByte = 4; break;
    }

    uint8_t req[64]{}, resp[64]{};
    req[0] = 0x51;
    req[1] = 0x28;
    req[2] = static_cast<uint8_t>(std::clamp(zone0to2, 0, 2));
    req[3] = 0x00;
    req[4] = modeByte;
    req[5] = bright;
    req[6] = r;
    req[7] = g;
    req[8] = b;
    req[9] = 0x00;
    req[10] = static_cast<uint8_t>(std::clamp(speedPct / 20, 0, 5));

    bool ok = xfer(fd, req, resp);
    close(fd);
    return ok;
}

bool ChakramXHid::saveProfile(const std::string &devnode) {
    int fd = open(devnode.c_str(), O_RDWR | O_CLOEXEC);
    if (fd < 0) return false;
    uint8_t req[64]{}, resp[64]{};
    req[0] = 0x50;
    req[1] = 0x03;
    bool ok = xfer(fd, req, resp);
    close(fd);
    return ok;
}

} // namespace rog
