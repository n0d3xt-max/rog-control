#pragma once

#include <memory>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

#include "../../common/device_ids.h"
#include "config_store.h"
#include "device_module.h"

namespace rog {

class AuraSyncHub {
public:
    AuraSyncHub(ConfigStore &store, EventEmitFn emitEvent);

    void load();
    nlohmann::json getState() const;
    nlohmann::json setState(const nlohmann::json &params,
                            const std::vector<std::unique_ptr<IDeviceModule>> &modules);
    const AuraState &state() const { return state_; }

private:
    void save() const;

    ConfigStore &store_;
    EventEmitFn emitEvent_;
    AuraState state_;
};

} // namespace rog
