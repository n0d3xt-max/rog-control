#pragma once

#include <cstdlib>
#include <string>
#include <unistd.h>

namespace rog {

static constexpr const char *ROG_CONTROL_VERSION = "0.1.0";

inline std::string defaultSocketPath() {
    if (const char *env = std::getenv("ROG_CONTROL_SOCKET"); env && *env) {
        return env;
    }
    if (const char *xdg = std::getenv("XDG_RUNTIME_DIR"); xdg && *xdg) {
        return std::string(xdg) + "/rog-control.sock";
    }
    return "/tmp/rog-control-" + std::to_string(getuid()) + ".sock";
}

inline std::string defaultConfigDir() {
    if (const char *env = std::getenv("ROG_CONTROL_CONFIG_DIR"); env && *env) {
        return env;
    }
    if (const char *xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg) {
        return std::string(xdg) + "/rog-control";
    }
    if (const char *home = std::getenv("HOME"); home && *home) {
        return std::string(home) + "/.config/rog-control";
    }
    return "/tmp/rog-control-config";
}

// JSON-RPC 2.0 error codes
static constexpr int RPC_PARSE_ERROR      = -32700;
static constexpr int RPC_INVALID_REQUEST  = -32600;
static constexpr int RPC_METHOD_NOT_FOUND = -32601;
static constexpr int RPC_INVALID_PARAMS   = -32602;
static constexpr int RPC_INTERNAL_ERROR   = -32603;
static constexpr int RPC_DEVICE_OFFLINE   = -32001;

} // namespace rog
