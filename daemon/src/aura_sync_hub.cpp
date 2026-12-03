#include "aura_sync_hub.h"

#include <algorithm>

namespace rog {

AuraSyncHub::AuraSyncHub(ConfigStore &store, EventEmitFn emitEvent)
    : store_(store), emitEvent_(std::move(emitEvent)) {}

void AuraSyncHub::load() {
    nlohmann::json j;
    if (!store_.load("aura.json", j)) return;
    state_.synced = j.value("synced", false);
    state_.mode = auraModeFromString(j.value("mode", std::string("static")));
    std::string hex = j.value("color", std::string("#FF0040"));
    hexToRgb(hex, state_.r, state_.g, state_.b);
    state_.brightness = std::clamp(j.value("brightness", 100), 0, 100);
    state_.speed = std::clamp(j.value("speed", 50), 0, 100);
}

void AuraSyncHub::save() const {
    store_.saveAtomic("aura.json", getState());
}

nlohmann::json AuraSyncHub::getState() const {
    return {
        {"synced", state_.synced},
        {"mode", auraModeToString(state_.mode)},
        {"color", rgbToHex(state_.r, state_.g, state_.b)},
        {"brightness", state_.brightness},
        {"speed", state_.speed}
    };
}

nlohmann::json AuraSyncHub::setState(const nlohmann::json &params,
                                     const std::vector<std::unique_ptr<IDeviceModule>> &modules) {
    if (params.contains("synced") && params["synced"].is_boolean()) {
        state_.synced = params["synced"].get<bool>();
    }
    if (params.contains("mode") && params["mode"].is_string()) {
        state_.mode = auraModeFromString(params["mode"].get<std::string>());
    }
    if (params.contains("color") && params["color"].is_string()) {
        hexToRgb(params["color"].get<std::string>(), state_.r, state_.g, state_.b);
    }
    if (params.contains("brightness") && params["brightness"].is_number_integer()) {
        state_.brightness = std::clamp(params["brightness"].get<int>(), 0, 100);
    }
    if (params.contains("speed") && params["speed"].is_number_integer()) {
        state_.speed = std::clamp(params["speed"].get<int>(), 0, 100);
    }
    save();

    if (state_.synced || params.value("apply", false)) {
        for (const auto &mod : modules) {
            if (mod->isConnected()) {
                mod->applyAuraSync(state_);
            }
        }
    }

    auto st = getState();
    if (emitEvent_) emitEvent_("aura", st);
    return st;
}

} // namespace rog
