#pragma once

#include <cstdint>
#include <string>

namespace rog {

static constexpr uint16_t VID_ASUS = 0x0B05;

// ASUS ROG Clavis USB-C DAC
static constexpr uint16_t PID_CLAVIS_MAIN = 0x195B;
static constexpr uint16_t PID_CLAVIS_ALT  = 0x19A8;

// ASUS ROG Chakram X Tri-Mode Gaming Mouse
static constexpr uint16_t PID_CHAKRAM_X_WIRED = 0x1A18;
static constexpr uint16_t PID_CHAKRAM_X_RF24  = 0x1A1A;
static constexpr uint16_t PID_CHAKRAM_X_BLE   = 0x1A1C;

// ASUS ROG Zephyrus G14 (GA401IV) N-Key Keyboard/Aura HID
static constexpr uint16_t PID_ZEPHYRUS_NKEY = 0x1866;

enum class AuraMode {
    Off = 0,
    Static = 1,
    Breathing = 2,
    ColorCycle = 3,
    Rainbow = 4,
    Reactive = 5
};

inline std::string auraModeToString(AuraMode m) {
    switch (m) {
        case AuraMode::Off:        return "off";
        case AuraMode::Static:     return "static";
        case AuraMode::Breathing:  return "breathing";
        case AuraMode::ColorCycle: return "cycle";
        case AuraMode::Rainbow:    return "rainbow";
        case AuraMode::Reactive:   return "reactive";
    }
    return "static";
}

inline AuraMode auraModeFromString(const std::string &s) {
    if (s == "off")       return AuraMode::Off;
    if (s == "static")    return AuraMode::Static;
    if (s == "breathing") return AuraMode::Breathing;
    if (s == "cycle")     return AuraMode::ColorCycle;
    if (s == "rainbow")   return AuraMode::Rainbow;
    if (s == "reactive" || s == "music" || s == "strobing") return AuraMode::Reactive;
    return AuraMode::Static;
}

struct AuraState {
    bool synced = false;
    AuraMode mode = AuraMode::Static;
    uint8_t r = 255;
    uint8_t g = 0;
    uint8_t b = 64;
    int brightness = 100; // 0..100
    int speed = 50;       // 0..100
};

inline std::string rgbToHex(uint8_t r, uint8_t g, uint8_t b) {
    char buf[8];
    snprintf(buf, sizeof(buf), "#%02X%02X%02X", r, g, b);
    return buf;
}

inline bool hexToRgb(const std::string &hex, uint8_t &r, uint8_t &g, uint8_t &b) {
    std::string s = hex;
    if (!s.empty() && s[0] == '#') s.erase(0, 1);
    if (s.size() != 6) return false;
    try {
        unsigned long v = std::stoul(s, nullptr, 16);
        r = static_cast<uint8_t>((v >> 16) & 0xFF);
        g = static_cast<uint8_t>((v >> 8) & 0xFF);
        b = static_cast<uint8_t>(v & 0xFF);
        return true;
    } catch (...) {
        return false;
    }
}

} // namespace rog
