#include "zephyrus_g14_module.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <regex>
#include <sstream>

#include "../../../common/ipc_protocol.h"

namespace fs = std::filesystem;

namespace rog {

namespace {

std::string runCmd(const std::string &cmd) {
    FILE *p = popen(cmd.c_str(), "r");
    if (!p) return {};
    std::string out;
    char buf[512];
    while (fgets(buf, sizeof(buf), p)) out += buf;
    pclose(p);
    return out;
}

std::string readFileTrim(const fs::path &p) {
    std::ifstream ifs(p);
    if (!ifs.is_open()) return {};
    std::string s;
    std::getline(ifs, s);
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) s.pop_back();
    return s;
}

double readLongFile(const fs::path &p) {
    std::string s = readFileTrim(p);
    if (s.empty()) return 0.0;
    try { return std::stod(s); } catch (...) { return 0.0; }
}

nlohmann::json curveToJson(const FanCurveState &c) {
    nlohmann::json pts = nlohmann::json::array();
    for (const auto &pt : c.points) {
        pts.push_back(nlohmann::json::array({pt.tempC, pt.speedPct}));
    }
    return {
        {"enabled", c.enabled},
        {"points", pts}
    };
}

bool parseBlock(const std::string &out, const std::string &fanName, FanCurveState &dst) {
    std::regex blockRx("fan:\\s*" + fanName +
                       "\\s*,\\s*pwm:\\s*\\(([^)]+)\\)\\s*,\\s*temp:\\s*\\(([^)]+)\\)\\s*,\\s*enabled:\\s*(true|false)");
    std::smatch m;
    if (!std::regex_search(out, m, blockRx)) return false;

    auto parseInts = [](const std::string &csv) {
        std::vector<int> vals;
        std::istringstream ss(csv);
        std::string tok;
        while (std::getline(ss, tok, ',')) {
            vals.push_back(std::atoi(tok.c_str()));
        }
        return vals;
    };

    auto pwms = parseInts(m[1].str());
    auto temps = parseInts(m[2].str());
    if (pwms.size() != 8 || temps.size() != 8) return false;

    dst.enabled = (m[3].str() == "true");
    for (size_t i = 0; i < 8; ++i) {
        dst.points[i].tempC = std::clamp(temps[i], 20, 100);
        dst.points[i].speedPct = std::clamp(static_cast<int>(std::round(pwms[i] * 100.0 / 255.0)), 0, 100);
    }
    return true;
}

} // namespace

std::string ZephyrusG14Module::profileToAsusArg(const std::string &p) const {
    if (p == "silent" || p == "quiet") return "Quiet";
    if (p == "turbo" || p == "performance") return "Performance";
    return "Balanced";
}

void ZephyrusG14Module::initialize(const std::string &configDir, EventEmitFn emitEvent) {
    store_ = std::make_unique<ConfigStore>(configDir);
    emitEvent_ = std::move(emitEvent);
    available_ = fs::exists("/sys/devices/platform/asus-nb-wmi");

    if (available_) {
        pollSystemState();
        pollFanCurves();
        pollTelemetry();
    }
}

void ZephyrusG14Module::pollSystemState() {
    // 1. Active thermal profile via asusctl v6 (parse only the "Active profile:" line)
    std::string prof = runCmd("asusctl profile get 2>/dev/null");
    std::istringstream piss(prof);
    std::string pline;
    while (std::getline(piss, pline)) {
        if (pline.find("Active profile") != std::string::npos) {
            if (pline.find("Quiet") != std::string::npos) profile_ = "silent";
            else if (pline.find("Performance") != std::string::npos) profile_ = "turbo";
            else if (pline.find("Balanced") != std::string::npos) profile_ = "balanced";
            break;
        }
    }

    // 2. Battery charge limit from sysfs
    std::string lim = readFileTrim("/sys/class/power_supply/BAT0/charge_control_end_threshold");
    if (!lim.empty()) {
        chargeLimit_ = std::clamp(std::atoi(lim.c_str()), 20, 100);
    }

    // 3. GPU mode via supergfxctl (bounded timeout so a busy supergfxd never blocks rogd)
    std::string gpu = runCmd("timeout 2 supergfxctl -g 2>/dev/null");
    while (!gpu.empty() && (gpu.back() == '\n' || gpu.back() == '\r' || gpu.back() == ' ')) gpu.pop_back();
    if (!gpu.empty()) gpuMode_ = gpu;

    // 4. White keyboard backlight level via asusctl leds get
    std::string led = runCmd("asusctl leds get 2>/dev/null");
    if (led.find("Off") != std::string::npos) backlightLevel_ = "off";
    else if (led.find("Low") != std::string::npos) backlightLevel_ = "low";
    else if (led.find("Med") != std::string::npos) backlightLevel_ = "med";
    else if (led.find("High") != std::string::npos) backlightLevel_ = "high";
}

void ZephyrusG14Module::pollFanCurves() {
    std::string out = runCmd("asusctl fan-curve --mod-profile " + profileToAsusArg(profile_) + " 2>/dev/null");
    if (out.empty()) return;
    parseBlock(out, "CPU", cpuCurve_);
    parseBlock(out, "GPU", gpuCurve_);
}

void ZephyrusG14Module::pollTelemetry() {
    std::error_code ec;
    for (const auto &entry : fs::directory_iterator("/sys/class/hwmon", ec)) {
        std::string name = readFileTrim(entry.path() / "name");
        if (name == "k10temp") {
            cpuTempC_ = readLongFile(entry.path() / "temp1_input") / 1000.0;
        } else if (name == "amdgpu") {
            gpuTempC_ = readLongFile(entry.path() / "temp1_input") / 1000.0;
            double p = readLongFile(entry.path() / "power1_average");
            if (p > 0.0) powerW_ = p / 1000000.0;
        } else if (name == "asus") {
            cpuFanRpm_ = static_cast<int>(readLongFile(entry.path() / "fan1_input"));
            gpuFanRpm_ = static_cast<int>(readLongFile(entry.path() / "fan2_input"));
        }
    }

    std::string cap = readFileTrim("/sys/class/power_supply/BAT0/capacity");
    if (!cap.empty()) batteryPct_ = std::clamp(std::atoi(cap.c_str()), 0, 100);
    std::string st = readFileTrim("/sys/class/power_supply/BAT0/status");
    if (!st.empty()) batteryStatus_ = st;
    double batW = readLongFile("/sys/class/power_supply/BAT0/power_now") / 1000000.0;
    if (batW > 0.1) powerW_ = batW;
}

void ZephyrusG14Module::emitState() {
    if (emitEvent_) emitEvent_("laptop", getStatus());
}

nlohmann::json ZephyrusG14Module::getStatus() const {
    return {
        {"connected", available_},
        {"model", "ASUS ROG Zephyrus G14 (GA401IV)"},
        {"profile", profile_},
        {"chargeLimit", chargeLimit_},
        {"gpuMode", gpuMode_},
        {"backlight", backlightLevel_},
        {"cpuTempC", std::round(cpuTempC_ * 10.0) / 10.0},
        {"gpuTempC", std::round(gpuTempC_ * 10.0) / 10.0},
        {"cpuFanRpm", cpuFanRpm_},
        {"gpuFanRpm", gpuFanRpm_},
        {"powerW", std::round(powerW_ * 10.0) / 10.0},
        {"batteryPct", batteryPct_},
        {"batteryStatus", batteryStatus_},
        {"fanCurves", {
            {"cpu", curveToJson(cpuCurve_)},
            {"gpu", curveToJson(gpuCurve_)}
        }}
    };
}

void ZephyrusG14Module::onHotplug(const std::string &, uint16_t, uint16_t,
                                  const std::string &, const std::string &) {
}

void ZephyrusG14Module::onTick() {
    if (!available_) return;
    if (++tickCounter_ < 4) return; // every 2 seconds
    tickCounter_ = 0;

    double prevCpu = cpuTempC_;
    int prevFan = cpuFanRpm_;
    pollTelemetry();
    if (std::fabs(cpuTempC_ - prevCpu) >= 1.0 || std::abs(cpuFanRpm_ - prevFan) >= 100) {
        emitState();
    }
}

bool ZephyrusG14Module::handleRpc(const std::string &method,
                                  const nlohmann::json &params,
                                  nlohmann::json &result,
                                  int &errCode,
                                  std::string &errMsg) {
    if (method == "laptop.get") {
        if (available_) {
            pollSystemState();
            pollFanCurves();
            pollTelemetry();
        }
        result = getStatus();
        return true;
    }

    if (!available_) {
        errCode = RPC_DEVICE_OFFLINE;
        errMsg = "asus-nb-wmi platform interface not found";
        return true;
    }

    if (method == "laptop.setProfile") {
        std::string p = params.value("profile", std::string());
        if (p == "silent" || p == "quiet") profile_ = "silent";
        else if (p == "balanced") profile_ = "balanced";
        else if (p == "turbo" || p == "performance") profile_ = "turbo";
        else {
            errCode = RPC_INVALID_PARAMS;
            errMsg = "profile must be silent, balanced, or turbo";
            return true;
        }
        std::string cmd = "asusctl profile set " + profileToAsusArg(profile_) + " >/dev/null 2>&1";
        (void)system(cmd.c_str());
        pollSystemState();
        pollFanCurves();
        emitState();
        result = getStatus();
        return true;
    }

    if (method == "laptop.setChargeLimit") {
        int lim = std::clamp(params.value("limit", 80), 20, 100);
        std::string cmd = "asusctl battery limit " + std::to_string(lim) + " >/dev/null 2>&1";
        (void)system(cmd.c_str());
        chargeLimit_ = lim;
        pollSystemState();
        emitState();
        result = getStatus();
        return true;
    }

    if (method == "laptop.setBacklight") {
        std::string lvl = params.value("level", std::string("med"));
        if (lvl != "off" && lvl != "low" && lvl != "med" && lvl != "high") {
            errCode = RPC_INVALID_PARAMS;
            errMsg = "level must be off, low, med, or high";
            return true;
        }
        std::string cmd = "asusctl leds set " + lvl + " >/dev/null 2>&1";
        (void)system(cmd.c_str());
        backlightLevel_ = lvl;
        emitState();
        result = getStatus();
        return true;
    }

    if (method == "laptop.setFanCurve") {
        if (params.value("reset", false)) {
            (void)system("asusctl fan-curve --default >/dev/null 2>&1");
            pollFanCurves();
            emitState();
            result = getStatus();
            return true;
        }

        std::string p = params.value("profile", profile_);
        std::string asusProf = profileToAsusArg(p);
        std::string fan = params.value("fan", std::string("cpu"));
        if (fan != "cpu" && fan != "gpu") {
            errCode = RPC_INVALID_PARAMS;
            errMsg = "fan must be cpu or gpu";
            return true;
        }
        bool enabled = params.value("enabled", true);

        std::string dataStr = params.value("data", std::string());
        if (dataStr.empty() && params.contains("points") && params["points"].is_array() && params["points"].size() == 8) {
            std::ostringstream oss;
            for (size_t i = 0; i < 8; ++i) {
                const auto &pt = params["points"][i];
                if (!pt.is_array() || pt.size() < 2) continue;
                int t = std::clamp(pt[0].get<int>(), 20, 100);
                int pct = std::clamp(pt[1].get<int>(), 0, 100);
                if (i > 0) oss << ",";
                oss << t << "c:" << pct << "%";
            }
            dataStr = oss.str();
        }

        std::string cmd = "asusctl fan-curve --mod-profile " + asusProf +
                          " --fan " + fan +
                          " --enable-fan-curve " + (enabled ? "true" : "false");
        if (!dataStr.empty()) cmd += " --data '" + dataStr + "'";
        cmd += " >/dev/null 2>&1";
        (void)system(cmd.c_str());

        pollFanCurves();
        emitState();
        result = getStatus();
        return true;
    }

    if (method == "laptop.setGpuMode") {
        std::string m = params.value("mode", std::string());
        std::string arg;
        if (m == "integrated" || m == "Integrated") arg = "Integrated";
        else if (m == "hybrid" || m == "Hybrid") arg = "Hybrid";
        else {
            errCode = RPC_INVALID_PARAMS;
            errMsg = "GA401IV supports 'integrated' or 'hybrid' GPU modes";
            return true;
        }
        std::string cmd = "timeout 5 supergfxctl -m " + arg + " >/dev/null 2>&1";
        (void)system(cmd.c_str());
        pollSystemState();
        emitState();
        result = getStatus();
        return true;
    }

    errCode = RPC_METHOD_NOT_FOUND;
    errMsg = "Unknown method: " + method;
    return true;
}

} // namespace rog
