#pragma once

#include <array>
#include <atomic>
#include <map>
#include <mutex>
#include <nlohmann/json.hpp>
#include <string>
#include <thread>

#include "../config_store.h"
#include "../device_module.h"

namespace rog {

struct FanCurvePoint {
    int tempC = 50;
    int speedPct = 50;
};

struct FanCurveState {
    bool enabled = false;
    std::array<FanCurvePoint, 8> points{{
        {30, 0}, {45, 15}, {55, 30}, {65, 45},
        {75, 60}, {85, 75}, {92, 90}, {98, 100}
    }};
};

struct FanCalibration {
    bool calibrated = false;
    int cpuMinRpm = 0;
    int cpuMaxRpm = 6500;
    int gpuMinRpm = 0;
    int gpuMaxRpm = 6500;
};

class ZephyrusG14Module : public IDeviceModule {
public:
    ZephyrusG14Module() = default;
    ~ZephyrusG14Module() override;

    std::string id() const override { return "laptop"; }
    std::string displayName() const override { return "ASUS ROG Zephyrus G14"; }
    std::string rpcPrefix() const override { return "laptop."; }

    void initialize(const std::string &configDir, EventEmitFn emitEvent) override;
    void shutdown() override;
    bool isConnected() const override { return available_; }
    nlohmann::json getStatus() const override;

    bool handleRpc(const std::string &method,
                   const nlohmann::json &params,
                   nlohmann::json &result,
                   int &errCode,
                   std::string &errMsg) override;

    // GA401IV has a single-zone white keyboard backlight (no RGB), so Aura Sync is a no-op
    void applyAuraSync(const AuraState &) override {}
    void onHotplug(const std::string &action, uint16_t vid, uint16_t pid,
                   const std::string &subsystem, const std::string &devnode) override;
    void onTick() override;

private:
    void loadConfig();
    void saveConfig() const;
    void pollTelemetry();
    void pollSystemState();
    void pollFanCurves();
    void emitState();
    std::string profileToAsusArg(const std::string &p) const;
    void applyCurveToAsusctl(const std::string &asusProf, const std::string &fan,
                             bool enabled, const std::array<FanCurvePoint, 8> &pts);
    void startCalibration();

    std::unique_ptr<ConfigStore> store_;
    EventEmitFn emitEvent_;
    mutable std::mutex mtx_;

    bool available_ = false;
    std::string profile_ = "balanced"; // silent | balanced | turbo
    int chargeLimit_ = 80;
    std::string gpuMode_ = "Hybrid";
    std::string backlightLevel_ = "med"; // off | low | med | high

    // Live telemetry from hwmon / power_supply
    double cpuTempC_ = 0.0;
    double gpuTempC_ = 0.0;
    int cpuFanRpm_ = 0;
    int gpuFanRpm_ = 0;
    double powerW_ = 0.0;
    int batteryPct_ = 100;
    std::string batteryStatus_ = "Unknown";

    // Active profile CPU & GPU 8-point fan curves + named presets
    FanCurveState cpuCurve_;
    FanCurveState gpuCurve_;
    std::string activeFanPreset_ = "balanced"; // quiet | balanced | aggressive | <custom>
    std::map<std::string, std::array<FanCurvePoint, 8>> customFanPresets_;

    // Fan 0%/100% RPM calibration
    FanCalibration calib_;
    std::atomic<bool> calibrating_{false};
    std::string calibStatus_;
    std::thread calibThread_;

    int tickCounter_ = 0;
};

} // namespace rog
