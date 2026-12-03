#pragma once

#include <atomic>
#include <chrono>
#include <memory>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

#include "aura_sync_hub.h"
#include "config_store.h"
#include "device_module.h"
#include "ipc_server.h"
#include "udev_monitor.h"

namespace rog {

class DaemonCore {
public:
    DaemonCore(std::string socketPath, std::string configDir);
    ~DaemonCore();

    void registerModule(std::unique_ptr<IDeviceModule> mod);
    bool start();
    void run();
    void stop();

private:
    nlohmann::json handleRpcRequest(int clientFd, const nlohmann::json &req);
    nlohmann::json buildFullStatus() const;

    std::string socketPath_;
    std::string configDir_;
    ConfigStore store_;
    IpcServer ipc_;
    UdevMonitor udev_;
    std::unique_ptr<AuraSyncHub> aura_;
    std::vector<std::unique_ptr<IDeviceModule>> modules_;
    std::atomic<bool> running_{false};
    std::chrono::steady_clock::time_point startedAt_;
};

} // namespace rog
