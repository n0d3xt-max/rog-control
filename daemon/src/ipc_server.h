#pragma once

#include <functional>
#include <nlohmann/json.hpp>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace rog {

using RpcHandler = std::function<nlohmann::json(int clientFd, const nlohmann::json &request)>;

class IpcServer {
public:
    IpcServer();
    ~IpcServer();

    bool start(const std::string &socketPath, RpcHandler handler);
    void stop();

    int listenFd() const { return listenFd_; }
    std::vector<int> clientFds() const;

    void acceptPending();
    void handleClientReadable(int fd);
    void disconnectClient(int fd);

    void subscribeClient(int fd, const std::vector<std::string> &topics);
    void broadcastEvent(const std::string &topic, const nlohmann::json &params);

private:
    struct ClientState {
        std::string rxBuf;
        std::set<std::string> topics;
    };

    bool sendLine(int fd, const std::string &line);

    std::string socketPath_;
    int listenFd_ = -1;
    RpcHandler handler_;
    std::unordered_map<int, ClientState> clients_;
};

} // namespace rog
