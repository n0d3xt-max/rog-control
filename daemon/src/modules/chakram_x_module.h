#pragma once

#include <array>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

#include "../config_store.h"
#include "../device_module.h"
#include "chakram_x_hid.h"

namespace rog {

struct ChakramLedZone {
    AuraMode mode = AuraMode::Static;
    uint8_t r = 255;
    uint8_t g = 0;
    uint8_t b = 64;
    int brightness = 100;
    int speed = 50;
};

struct ChakramProfileData {
    std::array<int, 4> dpiX{400, 800, 1600, 3200};
    std::array<int, 4> dpiY{400, 800, 1600, 3200};
    bool independentXY = false;
    int pollingHz = 1000;
    bool angleSnap = false;
    int angleTune = 0;
    int debounceMs = 12;
    std::string joystickMode = "analog"; // analog | digital
    int joystickDeadzone = 15;
    int joystickSensitivity = 50;
    nlohmann::json joystickBindings = {
        {"up", "W"}, {"down", "S"}, {"left", "A"}, {"right", "D"}
    };
    nlohmann::json buttons = nlohmann::json::array({
        "Left Click", "Right Click", "Middle Click",
        "Scroll Up", "Scroll Down",
        "Side Back", "Side Forward", "Side Sniper", "Side Macro",
        "DPI Cycle", "BT Pair"
    });
    std::string lod = "low"; // low | high
    std::string surfacePreset = "default";
    std::array<ChakramLedZone, 3> rgbZones; // 0=Logo, 1=Scroll, 2=Underglow
};

class ChakramXModule : public IDeviceModule {
public:
    ChakramXModule();
    ~ChakramXModule() override = default;

    std::string id() const override { return "chakram"; }
    std::string displayName() const override { return "ASUS ROG Chakram X"; }
    std::string rpcPrefix() const override { return "chakram."; }

    void initialize(const std::string &configDir, EventEmitFn emitEvent) override;
    void shutdown() override {}
    bool isConnected() const override { return transport_ != ChakramTransport::Disconnected; }
    nlohmann::json getStatus() const override;

    bool handleRpc(const std::string &method,
                   const nlohmann::json &params,
                   nlohmann::json &result,
                   int &errCode,
                   std::string &errMsg) override;

    void applyAuraSync(const AuraState &state) override;
    void onHotplug(const std::string &action, uint16_t vid, uint16_t pid,
                   const std::string &subsystem, const std::string &devnode) override;
    void onTick() override;

private:
    void loadConfig();
    void saveConfig() const;
    void emitState();
    void refreshFromHardware();

    std::unique_ptr<ConfigStore> store_;
    EventEmitFn emitEvent_;
    ChakramXHid hid_;

    std::string devnode_;
    ChakramTransport transport_ = ChakramTransport::Disconnected;
    int activeProfile_ = 1; // 1..5
    int activeDpiStage_ = 1; // 1..4
    int batteryPct_ = 100;
    bool charging_ = false;
    int sleepMin_ = 5;
    int lowBatteryPct_ = 20;
    bool lowBatNotified_ = false;

    std::array<ChakramProfileData, 5> profiles_;
    nlohmann::json macros_ = nlohmann::json::object();
    int tickCounter_ = 0;
};

} // namespace rog
