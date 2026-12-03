#pragma once

#include <array>
#include <chrono>
#include <map>
#include <nlohmann/json.hpp>
#include <string>
#include <sys/types.h>
#include <vector>

#include "../config_store.h"
#include "../device_module.h"
#include "clavis_hid_led.h"

namespace rog {

struct ClavisProfile {
    bool eqEnabled = true;
    std::array<double, 10> eq{3.0, 2.5, 1.0, 0.0, -0.5, 0.5, 1.5, 2.5, 3.5, 3.0};
    bool surroundEnabled = false;
    bool bassEnabled = true;
    int bassAmount = 35;
    bool reverbEnabled = false;
    int reverbRoom = 2;
    int voiceClarity = 0;
    bool limiterEnabled = true;
    double preampDb = 0.0;
};

class ClavisAudioModule : public IDeviceModule {
public:
    ClavisAudioModule();
    ~ClavisAudioModule() override;

    std::string id() const override { return "clavis"; }
    std::string displayName() const override { return "ASUS ROG Clavis"; }
    std::string rpcPrefix() const override { return "clavis."; }

    void initialize(const std::string &configDir, EventEmitFn emitEvent) override;
    void shutdown() override;
    bool isConnected() const override { return connected_; }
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

    // Hardware discovery & telemetry
    std::string findClavisPhysicalSink() const;
    std::string findClavisCaptureSource() const;
    int findClavisAlsaCard() const;
    void pollHardwareTelemetry();
    void pollMicAlsaState();

    // Bridge lifecycle
    std::string resolveBridgeBinary() const;
    bool startBridge();
    void stopBridge();
    bool sendBridgeCmd(const std::string &cmd);
    void syncAllStateToBridge();
    void setAsDefaultOutput();
    void pinBridgeToPhysicalSink();

    // Presets
    bool applyPreset(const std::string &name);

    // Mic & RNNoise
    void setMicMute(bool muted);
    void setMicVolume(int pct);
    void setMicAnc(const std::string &level);
    void startRnnoiseFilter(int vadThreshold);
    void stopRnnoiseFilter();

    // RGB
    void applyRgb(bool saveToFlash = true);

    std::unique_ptr<ConfigStore> store_;
    EventEmitFn emitEvent_;
    ClavisHidLed hidLed_;

    bool connected_ = false;
    bool bridgeRunning_ = false;
    pid_t bridgePid_ = -1;
    int bridgeStdinFd_ = -1;
    std::string physicalSink_;
    int alsaCard_ = -1;

    // Pending 200 ms stream re-pin timer
    bool pendingPin_ = false;
    std::chrono::steady_clock::time_point pinAt_;

    // RNNoise capture filter subprocess
    pid_t rnnoisePid_ = -1;
    std::string rnnoiseConfPath_;
    bool rnnoiseAvailable_ = false;

    // Audio & DSP state
    int bitDepth_ = 32;
    int sampleRate_ = 48000;
    bool bypass_ = false;
    std::string activePreset_ = "music";
    ClavisProfile dsp_;
    std::map<std::string, ClavisProfile> customProfiles_;

    // Mic state
    bool micMuted_ = false;
    int micVolume_ = 80;
    std::string micAncLevel_ = "off"; // off | low | medium | high

    // RGB state
    AuraMode rgbMode_ = AuraMode::Static;
    uint8_t rgbR_ = 255;
    uint8_t rgbG_ = 0;
    uint8_t rgbB_ = 64;
    int rgbBrightness_ = 100;
    int rgbSpeed_ = 50;

    // Live hardware telemetry from /proc/asound/card*/stream0
    bool hwRunning_ = false;
    int hwAltset_ = 0;
    double hwRateHz_ = 0.0;
    int hwPacketSize_ = 0;
    std::string hwStatusText_ = "Waiting for ROG Clavis...";
};

} // namespace rog
