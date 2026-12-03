#include "chakram_x_module.h"

#include <algorithm>
#include <cstdlib>

#include "../../../common/ipc_protocol.h"

namespace rog {

ChakramXModule::ChakramXModule() = default;

void ChakramXModule::initialize(const std::string &configDir, EventEmitFn emitEvent) {
    store_ = std::make_unique<ConfigStore>(configDir);
    emitEvent_ = std::move(emitEvent);
    loadConfig();
    refreshFromHardware();
}

void ChakramXModule::loadConfig() {
    nlohmann::json j;
    if (!store_ || !store_->load("chakram_x.json", j)) return;

    activeProfile_ = std::clamp(j.value("activeProfile", 1), 1, 5);
    sleepMin_ = j.value("sleepMin", 5);
    lowBatteryPct_ = std::clamp(j.value("lowBatteryPct", 20), 10, 50);
    if (j.contains("macros") && j["macros"].is_object()) macros_ = j["macros"];

    if (j.contains("profiles") && j["profiles"].is_array() && j["profiles"].size() == 5) {
        for (size_t i = 0; i < 5; ++i) {
            const auto &p = j["profiles"][i];
            auto &dst = profiles_[i];
            dst.independentXY = p.value("independentXY", false);
            dst.pollingHz = p.value("pollingHz", 1000);
            dst.angleSnap = p.value("angleSnap", false);
            dst.angleTune = std::clamp(p.value("angleTune", 0), -30, 30);
            dst.debounceMs = std::clamp(p.value("debounceMs", 12), 4, 32);
            dst.joystickMode = p.value("joystickMode", std::string("analog"));
            dst.joystickDeadzone = std::clamp(p.value("joystickDeadzone", 15), 0, 50);
            dst.joystickSensitivity = std::clamp(p.value("joystickSensitivity", 50), 1, 100);
            if (p.contains("joystickBindings")) dst.joystickBindings = p["joystickBindings"];
            if (p.contains("buttons") && p["buttons"].is_array() && p["buttons"].size() == 11) {
                dst.buttons = p["buttons"];
            }
            dst.lod = p.value("lod", std::string("low"));
            dst.surfacePreset = p.value("surfacePreset", std::string("default"));
            if (p.contains("dpiX") && p["dpiX"].is_array() && p["dpiX"].size() == 4) {
                for (int s = 0; s < 4; ++s) dst.dpiX[s] = std::clamp(p["dpiX"][s].get<int>(), 100, 36000);
            }
            if (p.contains("dpiY") && p["dpiY"].is_array() && p["dpiY"].size() == 4) {
                for (int s = 0; s < 4; ++s) dst.dpiY[s] = std::clamp(p["dpiY"][s].get<int>(), 100, 36000);
            }
            if (p.contains("rgbZones") && p["rgbZones"].is_array() && p["rgbZones"].size() == 3) {
                for (int z = 0; z < 3; ++z) {
                    const auto &rz = p["rgbZones"][z];
                    dst.rgbZones[z].mode = auraModeFromString(rz.value("mode", std::string("static")));
                    hexToRgb(rz.value("color", std::string("#FF0040")),
                             dst.rgbZones[z].r, dst.rgbZones[z].g, dst.rgbZones[z].b);
                    dst.rgbZones[z].brightness = std::clamp(rz.value("brightness", 100), 0, 100);
                    dst.rgbZones[z].speed = std::clamp(rz.value("speed", 50), 0, 100);
                }
            }
        }
    }
}

void ChakramXModule::saveConfig() const {
    if (!store_) return;
    nlohmann::json profs = nlohmann::json::array();
    for (const auto &p : profiles_) {
        nlohmann::json zones = nlohmann::json::array();
        for (const auto &z : p.rgbZones) {
            zones.push_back({
                {"mode", auraModeToString(z.mode)},
                {"color", rgbToHex(z.r, z.g, z.b)},
                {"brightness", z.brightness},
                {"speed", z.speed}
            });
        }
        profs.push_back({
            {"dpiX", p.dpiX},
            {"dpiY", p.dpiY},
            {"independentXY", p.independentXY},
            {"pollingHz", p.pollingHz},
            {"angleSnap", p.angleSnap},
            {"angleTune", p.angleTune},
            {"debounceMs", p.debounceMs},
            {"joystickMode", p.joystickMode},
            {"joystickDeadzone", p.joystickDeadzone},
            {"joystickSensitivity", p.joystickSensitivity},
            {"joystickBindings", p.joystickBindings},
            {"buttons", p.buttons},
            {"lod", p.lod},
            {"surfacePreset", p.surfacePreset},
            {"rgbZones", zones}
        });
    }

    store_->saveAtomic("chakram_x.json", {
        {"activeProfile", activeProfile_},
        {"sleepMin", sleepMin_},
        {"lowBatteryPct", lowBatteryPct_},
        {"profiles", profs},
        {"macros", macros_}
    });
}

void ChakramXModule::emitState() {
    if (emitEvent_) emitEvent_("chakram", getStatus());
}

void ChakramXModule::refreshFromHardware() {
    auto dev = ChakramXHid::detectDevice();
    devnode_ = dev.devnode;
    transport_ = dev.transport;
    if (transport_ == ChakramTransport::Disconnected) return;

    auto snap = hid_.readSnapshot(devnode_);
    if (!snap.ok) return;

    activeProfile_ = snap.activeProfile;
    activeDpiStage_ = snap.activeDpiStage;
    batteryPct_ = snap.batteryPct;
    charging_ = snap.charging;

    auto &cur = profiles_[activeProfile_ - 1];
    cur.dpiX = snap.dpiX;
    cur.dpiY = snap.dpiY;
    cur.pollingHz = snap.pollingHz;
    cur.debounceMs = snap.debounceMs;

    if (!charging_ && batteryPct_ > 0 && batteryPct_ <= lowBatteryPct_) {
        if (!lowBatNotified_) {
            lowBatNotified_ = true;
            std::string cmd = "notify-send -u normal 'ASUS ROG Chakram X' 'Battery low (" +
                              std::to_string(batteryPct_) + "%)' 2>/dev/null &";
            (void)system(cmd.c_str());
        }
    } else if (batteryPct_ > lowBatteryPct_ + 5 || charging_) {
        lowBatNotified_ = false;
    }
}

nlohmann::json ChakramXModule::getStatus() const {
    const auto &cur = profiles_[activeProfile_ - 1];
    nlohmann::json zones = nlohmann::json::array();
    static const char *kZoneNames[3] = {"logo", "scroll", "underglow"};
    for (int z = 0; z < 3; ++z) {
        zones.push_back({
            {"name", kZoneNames[z]},
            {"mode", auraModeToString(cur.rgbZones[z].mode)},
            {"color", rgbToHex(cur.rgbZones[z].r, cur.rgbZones[z].g, cur.rgbZones[z].b)},
            {"brightness", cur.rgbZones[z].brightness},
            {"speed", cur.rgbZones[z].speed}
        });
    }

    return {
        {"connected", isConnected()},
        {"transport", chakramTransportToString(transport_)},
        {"devnode", devnode_},
        {"maxPollingHz", (transport_ == ChakramTransport::Wired) ? 8000 : 1000},
        {"batteryPct", batteryPct_},
        {"charging", charging_},
        {"activeProfile", activeProfile_},
        {"activeDpiStage", activeDpiStage_},
        {"dpiX", cur.dpiX},
        {"dpiY", cur.dpiY},
        {"independentXY", cur.independentXY},
        {"pollingHz", cur.pollingHz},
        {"angleSnap", cur.angleSnap},
        {"angleTune", cur.angleTune},
        {"debounceMs", cur.debounceMs},
        {"joystick", {
            {"mode", cur.joystickMode},
            {"deadzone", cur.joystickDeadzone},
            {"sensitivity", cur.joystickSensitivity},
            {"bindings", cur.joystickBindings}
        }},
        {"buttons", cur.buttons},
        {"lod", cur.lod},
        {"surfacePreset", cur.surfacePreset},
        {"sleepMin", sleepMin_},
        {"lowBatteryPct", lowBatteryPct_},
        {"rgbZones", zones},
        {"macros", macros_}
    };
}

void ChakramXModule::applyAuraSync(const AuraState &state) {
    if (!isConnected()) return;
    auto &cur = profiles_[activeProfile_ - 1];
    for (int z = 0; z < 3; ++z) {
        cur.rgbZones[z].mode = state.mode;
        cur.rgbZones[z].r = state.r;
        cur.rgbZones[z].g = state.g;
        cur.rgbZones[z].b = state.b;
        cur.rgbZones[z].brightness = state.brightness;
        cur.rgbZones[z].speed = state.speed;
        hid_.setLedZone(devnode_, z, state.mode, state.r, state.g, state.b, state.brightness, state.speed);
    }
    hid_.saveProfile(devnode_);
    saveConfig();
    emitState();
}

void ChakramXModule::onHotplug(const std::string &, uint16_t vid, uint16_t pid,
                               const std::string &, const std::string &) {
    if (vid != VID_ASUS) return;
    if (pid != PID_CHAKRAM_X_WIRED && pid != PID_CHAKRAM_X_RF24 && pid != PID_CHAKRAM_X_BLE) return;
    refreshFromHardware();
    emitState();
}

void ChakramXModule::onTick() {
    // Poll battery/active profile every 5 seconds (10 ticks @ 500 ms)
    if (++tickCounter_ < 10) return;
    tickCounter_ = 0;

    auto prevTr = transport_;
    int prevBat = batteryPct_;
    bool prevChg = charging_;
    int prevProf = activeProfile_;
    int prevStage = activeDpiStage_;

    refreshFromHardware();
    if (transport_ != prevTr || batteryPct_ != prevBat || charging_ != prevChg ||
        activeProfile_ != prevProf || activeDpiStage_ != prevStage) {
        emitState();
    }
}

bool ChakramXModule::handleRpc(const std::string &method,
                               const nlohmann::json &params,
                               nlohmann::json &result,
                               int &errCode,
                               std::string &errMsg) {
    if (method == "chakram.get") {
        refreshFromHardware();
        result = getStatus();
        return true;
    }
    if (!isConnected() && method != "chakram.setMacro") {
        errCode = RPC_DEVICE_OFFLINE;
        errMsg = "ASUS ROG Chakram X is not connected";
        return true;
    }

    auto &cur = profiles_[activeProfile_ - 1];
    bool wired = (transport_ == ChakramTransport::Wired);

    if (method == "chakram.setProfile") {
        int p = std::clamp(params.value("active", activeProfile_), 1, 5);
        activeProfile_ = p;
        hid_.setActiveProfile(devnode_, activeProfile_);
        refreshFromHardware();
        saveConfig();
        emitState();
        result = getStatus();
        return true;
    }

    if (method == "chakram.setPerformance") {
        if (params.contains("independentXY")) cur.independentXY = params["independentXY"].get<bool>();
        if (params.contains("stage") && params.contains("dpi")) {
            int s = std::clamp(params["stage"].get<int>() - 1, 0, 3);
            int dx = std::clamp((params["dpi"].get<int>() / 50) * 50, 100, 36000);
            int dy = params.contains("dpiY")
                ? std::clamp((params["dpiY"].get<int>() / 50) * 50, 100, 36000) : dx;
            cur.dpiX[s] = dx;
            cur.dpiY[s] = cur.independentXY ? dy : dx;
            hid_.setDpiStage(devnode_, s, cur.dpiX[s], cur.dpiY[s]);
        }
        if (params.contains("pollingHz")) {
            int hz = params["pollingHz"].get<int>();
            if (!wired && hz > 1000) {
                errCode = RPC_INVALID_PARAMS;
                errMsg = "Polling rates above 1000 Hz require wired USB-C connection (0B05:1A18)";
                return true;
            }
            if (hid_.setPollingRate(devnode_, hz, wired)) {
                cur.pollingHz = hz;
            }
        }
        if (params.contains("debounceMs")) {
            cur.debounceMs = std::clamp(params["debounceMs"].get<int>(), 4, 32);
            hid_.setDebounceMs(devnode_, cur.debounceMs);
        }
        if (params.contains("angleSnap")) {
            cur.angleSnap = params["angleSnap"].get<bool>();
            hid_.setAngleSnapping(devnode_, cur.angleSnap);
        }
        if (params.contains("angleTune")) {
            cur.angleTune = std::clamp(params["angleTune"].get<int>(), -30, 30);
            hid_.setAngleTuning(devnode_, cur.angleTune);
        }
        hid_.saveProfile(devnode_);
        saveConfig();
        emitState();
        result = getStatus();
        return true;
    }

    if (method == "chakram.setButton") {
        int idx = params.value("input", -1);
        std::string action = params.value("action", std::string());
        if (idx < 0 || idx >= 11 || action.empty()) {
            errCode = RPC_INVALID_PARAMS;
            errMsg = "input must be 0..10 and action non-empty";
            return true;
        }
        cur.buttons[idx] = action;
        saveConfig();
        emitState();
        result = getStatus();
        return true;
    }

    if (method == "chakram.setJoystick") {
        if (params.contains("mode")) cur.joystickMode = params["mode"].get<std::string>();
        if (params.contains("deadzone")) cur.joystickDeadzone = std::clamp(params["deadzone"].get<int>(), 0, 50);
        if (params.contains("sensitivity")) cur.joystickSensitivity = std::clamp(params["sensitivity"].get<int>(), 1, 100);
        if (params.contains("bindings") && params["bindings"].is_object()) {
            cur.joystickBindings = params["bindings"];
        }
        saveConfig();
        emitState();
        result = getStatus();
        return true;
    }

    if (method == "chakram.setSurface") {
        if (params.contains("lod")) {
            cur.lod = params["lod"].get<std::string>();
            hid_.setLod(devnode_, cur.lod == "high");
        }
        if (params.contains("preset")) cur.surfacePreset = params["preset"].get<std::string>();
        hid_.saveProfile(devnode_);
        saveConfig();
        emitState();
        result = getStatus();
        return true;
    }

    if (method == "chakram.setPower") {
        if (params.contains("sleepMin")) sleepMin_ = params["sleepMin"].get<int>();
        if (params.contains("lowBatteryPct")) lowBatteryPct_ = std::clamp(params["lowBatteryPct"].get<int>(), 10, 50);
        hid_.setPower(devnode_, sleepMin_, lowBatteryPct_);
        saveConfig();
        emitState();
        result = getStatus();
        return true;
    }

    if (method == "chakram.setRgb") {
        std::string zone = params.value("zone", std::string("all"));
        AuraMode mode = params.contains("mode") ? auraModeFromString(params["mode"].get<std::string>()) : cur.rgbZones[0].mode;
        uint8_t r = cur.rgbZones[0].r, g = cur.rgbZones[0].g, b = cur.rgbZones[0].b;
        if (params.contains("color")) hexToRgb(params["color"].get<std::string>(), r, g, b);
        int bright = std::clamp(params.value("brightness", 100), 0, 100);
        int speed = std::clamp(params.value("speed", 50), 0, 100);

        auto applyOne = [&](int z) {
            cur.rgbZones[z].mode = mode;
            cur.rgbZones[z].r = r; cur.rgbZones[z].g = g; cur.rgbZones[z].b = b;
            cur.rgbZones[z].brightness = bright;
            cur.rgbZones[z].speed = speed;
            hid_.setLedZone(devnode_, z, mode, r, g, b, bright, speed);
        };

        if (zone == "all") { applyOne(0); applyOne(1); applyOne(2); }
        else if (zone == "logo") applyOne(0);
        else if (zone == "scroll") applyOne(1);
        else if (zone == "underglow") applyOne(2);
        else {
            errCode = RPC_INVALID_PARAMS;
            errMsg = "zone must be all, logo, scroll, or underglow";
            return true;
        }
        hid_.saveProfile(devnode_);
        saveConfig();
        emitState();
        result = getStatus();
        return true;
    }

    if (method == "chakram.setMacro") {
        std::string name = params.value("name", std::string());
        if (name.empty()) {
            errCode = RPC_INVALID_PARAMS;
            errMsg = "Macro name required";
            return true;
        }
        if (params.value("delete", false)) {
            macros_.erase(name);
        } else {
            macros_[name] = {
                {"repeat", params.value("repeat", std::string("once"))},
                {"steps", params.value("steps", nlohmann::json::array())}
            };
        }
        saveConfig();
        emitState();
        result = getStatus();
        return true;
    }

    errCode = RPC_METHOD_NOT_FOUND;
    errMsg = "Unknown method: " + method;
    return true;
}

} // namespace rog
