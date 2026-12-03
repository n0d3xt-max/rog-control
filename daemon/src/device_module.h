#pragma once

#include <functional>
#include <nlohmann/json.hpp>
#include <string>

#include "../../common/device_ids.h"

namespace rog {

using EventEmitFn = std::function<void(const std::string &topic, const nlohmann::json &payload)>;

class IDeviceModule {
public:
    virtual ~IDeviceModule() = default;

    // Short module identifier: "clavis", "chakram", "laptop"
    virtual std::string id() const = 0;

    // Human-readable name
    virtual std::string displayName() const = 0;

    // Namespace prefix for JSON-RPC methods (e.g., "clavis.")
    virtual std::string rpcPrefix() const = 0;

    // Called once at daemon startup with event callback and config directory
    virtual void initialize(const std::string &configDir, EventEmitFn emitEvent) = 0;

    // Clean shutdown
    virtual void shutdown() = 0;

    // Whether the target hardware is currently attached/available
    virtual bool isConnected() const = 0;

    // Current module state snapshot
    virtual nlohmann::json getStatus() const = 0;

    // Handle a JSON-RPC method matching rpcPrefix(). Returns true if handled.
    virtual bool handleRpc(const std::string &method,
                           const nlohmann::json &params,
                           nlohmann::json &result,
                           int &errCode,
                           std::string &errMsg) = 0;

    // Apply unified Aura Sync state when AuraSyncHub is synced
    virtual void applyAuraSync(const AuraState &state) = 0;

    // Called on USB/hidraw hotplug events for matching VID:PID
    virtual void onHotplug(const std::string &action, uint16_t vid, uint16_t pid,
                           const std::string &subsystem, const std::string &devnode) = 0;

    // Periodic tick (~500 ms) for telemetry & watchdog
    virtual void onTick() = 0;
};

} // namespace rog
