#include "ipc_server.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include "../../common/ipc_protocol.h"

namespace rog {

static bool setNonBlocking(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) return false;
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
}

IpcServer::IpcServer() = default;

IpcServer::~IpcServer() {
    stop();
}

bool IpcServer::start(const std::string &socketPath, RpcHandler handler) {
    socketPath_ = socketPath;
    handler_ = std::move(handler);

    unlink(socketPath_.c_str());

    listenFd_ = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (listenFd_ < 0) return false;
    setNonBlocking(listenFd_);

    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (socketPath_.size() >= sizeof(addr.sun_path)) {
        close(listenFd_);
        listenFd_ = -1;
        return false;
    }
    std::strncpy(addr.sun_path, socketPath_.c_str(), sizeof(addr.sun_path) - 1);

    if (bind(listenFd_, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0) {
        close(listenFd_);
        listenFd_ = -1;
        return false;
    }
    chmod(socketPath_.c_str(), 0600);

    if (listen(listenFd_, 16) != 0) {
        close(listenFd_);
        listenFd_ = -1;
        unlink(socketPath_.c_str());
        return false;
    }
    return true;
}

void IpcServer::stop() {
    for (auto &kv : clients_) {
        close(kv.first);
    }
    clients_.clear();
    if (listenFd_ >= 0) {
        close(listenFd_);
        listenFd_ = -1;
    }
    if (!socketPath_.empty()) {
        unlink(socketPath_.c_str());
        socketPath_.clear();
    }
}

std::vector<int> IpcServer::clientFds() const {
    std::vector<int> fds;
    fds.reserve(clients_.size());
    for (const auto &kv : clients_) fds.push_back(kv.first);
    return fds;
}

void IpcServer::acceptPending() {
    if (listenFd_ < 0) return;
    while (true) {
        int cfd = accept4(listenFd_, nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
        if (cfd < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            break;
        }
        clients_[cfd] = ClientState{};
    }
}

void IpcServer::disconnectClient(int fd) {
    auto it = clients_.find(fd);
    if (it != clients_.end()) {
        close(fd);
        clients_.erase(it);
    }
}

bool IpcServer::sendLine(int fd, const std::string &line) {
    std::string data = line + "\n";
    const char *p = data.data();
    size_t left = data.size();
    int retries = 0;
    while (left > 0) {
        ssize_t w = send(fd, p, left, MSG_NOSIGNAL);
        if (w > 0) {
            p += w;
            left -= static_cast<size_t>(w);
            retries = 0;
        } else if (w < 0 && (errno == EAGAIN || errno == EWOULDBLOCK) && retries < 20) {
            usleep(1000);
            retries++;
        } else {
            return false;
        }
    }
    return true;
}

void IpcServer::handleClientReadable(int fd) {
    auto it = clients_.find(fd);
    if (it == clients_.end()) return;

    char buf[4096];
    while (true) {
        ssize_t n = recv(fd, buf, sizeof(buf), 0);
        if (n > 0) {
            it->second.rxBuf.append(buf, static_cast<size_t>(n));
            if (it->second.rxBuf.size() > 1024 * 1024) {
                disconnectClient(fd);
                return;
            }
        } else if (n == 0) {
            disconnectClient(fd);
            return;
        } else {
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            disconnectClient(fd);
            return;
        }
    }

    // Process complete NDJSON lines
    while (true) {
        auto nl = it->second.rxBuf.find('\n');
        if (nl == std::string::npos) break;
        std::string line = it->second.rxBuf.substr(0, nl);
        it->second.rxBuf.erase(0, nl + 1);
        if (line.empty()) continue;

        nlohmann::json resp;
        try {
            auto req = nlohmann::json::parse(line);
            if (handler_) {
                resp = handler_(fd, req);
            }
        } catch (const std::exception &e) {
            resp = {
                {"jsonrpc", "2.0"},
                {"id", nullptr},
                {"error", {{"code", RPC_PARSE_ERROR}, {"message", e.what()}}}
            };
        }
        if (!resp.is_null()) {
            if (!sendLine(fd, resp.dump())) {
                disconnectClient(fd);
                return;
            }
        }
        // Handler might have disconnected client; re-check iterator
        it = clients_.find(fd);
        if (it == clients_.end()) return;
    }
}

void IpcServer::subscribeClient(int fd, const std::vector<std::string> &topics) {
    auto it = clients_.find(fd);
    if (it == clients_.end()) return;
    if (topics.empty()) {
        it->second.topics.insert("*");
    } else {
        for (const auto &t : topics) it->second.topics.insert(t);
    }
}

void IpcServer::broadcastEvent(const std::string &topic, const nlohmann::json &params) {
    nlohmann::json msg = {
        {"jsonrpc", "2.0"},
        {"method", "event." + topic},
        {"params", params}
    };
    std::string line = msg.dump();

    std::vector<int> dead;
    for (const auto &kv : clients_) {
        if (kv.second.topics.count("*") || kv.second.topics.count(topic)) {
            if (!sendLine(kv.first, line)) {
                dead.push_back(kv.first);
            }
        }
    }
    for (int fd : dead) disconnectClient(fd);
}

} // namespace rog
