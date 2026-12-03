#include "daemon_core.h"

#include <cstdio>
#include <poll.h>
#include <vector>

#include "../../common/ipc_protocol.h"

namespace rog {

DaemonCore::DaemonCore(std::string socketPath, std::string configDir)
    : socketPath_(std::move(socketPath)),
      configDir_(std::move(configDir)),
      store_(configDir_) {
    aura_ = std::make_unique<AuraSyncHub>(
        store_, [this](const std::string &topic, const nlohmann::json &payload) {
            ipc_.broadcastEvent(topic, payload);
        });
}

DaemonCore::~DaemonCore() {
    stop();
}

void DaemonCore::registerModule(std::unique_ptr<IDeviceModule> mod) {
    modules_.push_back(std::move(mod));
}

bool DaemonCore::start() {
    startedAt_ = std::chrono::steady_clock::now();
    aura_->load();

    auto emitFn = [this](const std::string &topic, const nlohmann::json &payload) {
        ipc_.broadcastEvent(topic, payload);
    };

    for (auto &mod : modules_) {
        mod->initialize(configDir_, emitFn);
    }

    if (!ipc_.start(socketPath_, [this](int fd, const nlohmann::json &req) {
            return handleRpcRequest(fd, req);
        })) {
        fprintf(stderr, "[rogd] Failed to bind IPC socket: %s\n", socketPath_.c_str());
        return false;
    }

    if (!udev_.start([this](const std::string &action, uint16_t vid, uint16_t pid,
                            const std::string &subsys, const std::string &devnode) {
            for (auto &mod : modules_) {
                mod->onHotplug(action, vid, pid, subsys, devnode);
            }
            if (action == "add" && aura_->state().synced) {
                for (auto &mod : modules_) {
                    if (mod->isConnected()) mod->applyAuraSync(aura_->state());
                }
            }
            ipc_.broadcastEvent("devices", buildFullStatus());
        })) {
        fprintf(stderr, "[rogd] Warning: udev hotplug monitor unavailable\n");
    }

    running_ = true;
    fprintf(stderr, "[rogd] v%s listening on %s (%zu modules loaded)\n",
            ROG_CONTROL_VERSION, socketPath_.c_str(), modules_.size());
    return true;
}

void DaemonCore::run() {
    auto nextTick = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);

    while (running_) {
        std::vector<struct pollfd> pfds;
        int listenFd = ipc_.listenFd();
        if (listenFd >= 0) pfds.push_back({listenFd, POLLIN, 0});
        int udevFd = udev_.fd();
        if (udevFd >= 0) pfds.push_back({udevFd, POLLIN, 0});

        auto clientFds = ipc_.clientFds();
        for (int cfd : clientFds) {
            pfds.push_back({cfd, POLLIN, 0});
        }

        auto now = std::chrono::steady_clock::now();
        int timeoutMs = static_cast<int>(
            std::chrono::duration_cast<std::chrono::milliseconds>(nextTick - now).count());
        if (timeoutMs < 10) timeoutMs = 10;
        if (timeoutMs > 250) timeoutMs = 250;

        int ret = poll(pfds.data(), pfds.size(), timeoutMs);
        if (ret > 0) {
            for (const auto &p : pfds) {
                if (!(p.revents & (POLLIN | POLLHUP | POLLERR))) continue;
                if (p.fd == listenFd) {
                    ipc_.acceptPending();
                } else if (p.fd == udevFd) {
                    udev_.handleReadable();
                } else {
                    if (p.revents & POLLIN) {
                        ipc_.handleClientReadable(p.fd);
                    } else {
                        ipc_.disconnectClient(p.fd);
                    }
                }
            }
        }

        now = std::chrono::steady_clock::now();
        if (now >= nextTick) {
            nextTick = now + std::chrono::milliseconds(500);
            for (auto &mod : modules_) {
                mod->onTick();
            }
        }
    }
}

void DaemonCore::stop() {
    if (!running_.exchange(false)) return;
    udev_.stop();
    ipc_.stop();
    for (auto &mod : modules_) {
        mod->shutdown();
    }
}

nlohmann::json DaemonCore::buildFullStatus() const {
    auto uptime = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::steady_clock::now() - startedAt_).count();
    nlohmann::json mods = nlohmann::json::object();
    nlohmann::json connected = nlohmann::json::array();
    for (const auto &mod : modules_) {
        mods[mod->id()] = mod->getStatus();
        if (mod->isConnected()) connected.push_back(mod->id());
    }
    return {
        {"version", ROG_CONTROL_VERSION},
        {"uptimeSec", uptime},
        {"connectedDevices", connected},
        {"aura", aura_->getState()},
        {"modules", mods}
    };
}

nlohmann::json DaemonCore::handleRpcRequest(int clientFd, const nlohmann::json &req) {
    nlohmann::json id = req.contains("id") ? req["id"] : nlohmann::json(nullptr);
    if (!req.is_object() || !req.contains("method") || !req["method"].is_string()) {
        return {
            {"jsonrpc", "2.0"},
            {"id", id},
            {"error", {{"code", RPC_INVALID_REQUEST}, {"message", "Invalid JSON-RPC request"}}}
        };
    }

    std::string method = req["method"].get<std::string>();
    nlohmann::json params = req.contains("params") && req["params"].is_object()
        ? req["params"] : nlohmann::json::object();

    auto makeOk = [&](const nlohmann::json &res) -> nlohmann::json {
        return {{"jsonrpc", "2.0"}, {"id", id}, {"result", res}};
    };
    auto makeErr = [&](int code, const std::string &msg) -> nlohmann::json {
        return {{"jsonrpc", "2.0"}, {"id", id}, {"error", {{"code", code}, {"message", msg}}}};
    };

    if (method == "daemon.ping") {
        auto uptime = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::steady_clock::now() - startedAt_).count();
        return makeOk({{"version", ROG_CONTROL_VERSION}, {"uptimeSec", uptime}});
    }
    if (method == "daemon.status") {
        return makeOk(buildFullStatus());
    }
    if (method == "daemon.subscribe") {
        std::vector<std::string> topics;
        if (params.contains("topics") && params["topics"].is_array()) {
            for (const auto &t : params["topics"]) {
                if (t.is_string()) topics.push_back(t.get<std::string>());
            }
        }
        ipc_.subscribeClient(clientFd, topics);
        return makeOk({{"ok", true}});
    }
    if (method == "aura.get") {
        return makeOk(aura_->getState());
    }
    if (method == "aura.set") {
        return makeOk(aura_->setState(params, modules_));
    }

    for (auto &mod : modules_) {
        const std::string prefix = mod->rpcPrefix();
        if (method.rfind(prefix, 0) == 0) {
            nlohmann::json result;
            int errCode = 0;
            std::string errMsg;
            mod->handleRpc(method, params, result, errCode, errMsg);
            if (errCode != 0) return makeErr(errCode, errMsg);
            return makeOk(result);
        }
    }

    return makeErr(RPC_METHOD_NOT_FOUND, "Unknown method: " + method);
}

} // namespace rog
