#include "zephyrus_g14_module.h"

#include <algorithm>
#include <chrono>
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

nlohmann::json pointsToJson(const std::array<FanCurvePoint, 8> &pts) {
    nlohmann::json arr = nlohmann::json::array();
    for (const auto &pt : pts) {
        arr.push_back(nlohmann::json::array({pt.tempC, pt.speedPct}));
    }
    return arr;
}

nlohmann::json curveToJson(const FanCurveState &c) {
    return {
        {"enabled", c.enabled},
        {"points", pointsToJson(c.points)}
    };
}

bool jsonToPoints(const nlohmann::json &arr, std::array<FanCurvePoint, 8> &out) {
    if (!arr.is_array() || arr.size() != 8) return false;
    for (size_t i = 0; i < 8; ++i) {
        if (!arr[i].is_array() || arr[i].size() < 2) return false;
        out[i].tempC = std::clamp(arr[i][0].get<int>(), 20, 100);
        out[i].speedPct = std::clamp(arr[i][1].get<int>(), 0, 100);
    }
    return true;
}

bool builtinFanPreset(const std::string &name, std::array<FanCurvePoint, 8> &out) {
    if (name == "quiet") {
        out = {{{30, 0}, {45, 10}, {55, 20}, {65, 30}, {75, 45}, {85, 60}, {92, 75}, {98, 90}}};
        return true;
    }
    if (name == "balanced") {
        out = {{{30, 0}, {45, 15}, {55, 30}, {65, 45}, {75, 60}, {85, 75}, {92, 90}, {98, 100}}};
        return true;
    }
    if (name == "aggressive") {
        out = {{{30, 20}, {42, 35}, {52, 50}, {62, 65}, {72, 80}, {82, 92}, {90, 100}, {98, 100}}};
        return true;
    }
    return false;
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

std::pair<int, int> readLiveFanRpms() {
    std::error_code ec;
    for (const auto &entry : fs::directory_iterator("/sys/class/hwmon", ec)) {
        if (readFileTrim(entry.path() / "name") == "asus") {
            int f1 = static_cast<int>(readLongFile(entry.path() / "fan1_input"));
            int f2 = static_cast<int>(readLongFile(entry.path() / "fan2_input"));
            return {f1, f2};
        }
    }
    return {0, 0};
}

} // namespace

ZephyrusG14Module::~ZephyrusG14Module() {
    shutdown();
}

void ZephyrusG14Module::shutdown() {
    if (calibThread_.joinable()) {
        calibThread_.join();
    }
}

std::string ZephyrusG14Module::profileToAsusArg(const std::string &p) const {
    if (p == "silent" || p == "quiet") return "Quiet";
    if (p == "turbo" || p == "performance") return "Performance";
    return "Balanced";
}

void ZephyrusG14Module::loadConfig() {
    nlohmann::json j;
    if (!store_ || !store_->load("laptop.json", j)) return;

    activeFanPreset_ = j.value("activeFanPreset", std::string("balanced"));

    if (j.contains("calibration") && j["calibration"].is_object()) {
        const auto &c = j["calibration"];
        calib_.calibrated = c.value("calibrated", false);
        calib_.cpuMinRpm = c.value("cpuMinRpm", 0);
        calib_.cpuMaxRpm = c.value("cpuMaxRpm", 6500);
        calib_.gpuMinRpm = c.value("gpuMinRpm", 0);
        calib_.gpuMaxRpm = c.value("gpuMaxRpm", 6500);
    }

    if (j.contains("customFanPresets") && j["customFanPresets"].is_object()) {
        for (auto it = j["customFanPresets"].begin(); it != j["customFanPresets"].end(); ++it) {
            std::array<FanCurvePoint, 8> pts;
            if (jsonToPoints(it.value(), pts)) {
                customFanPresets_[it.key()] = pts;
            }
        }
    }
}

void ZephyrusG14Module::saveConfig() const {
    if (!store_) return;
    nlohmann::json customs = nlohmann::json::object();
    for (const auto &kv : customFanPresets_) {
        customs[kv.first] = pointsToJson(kv.second);
    }
    store_->saveAtomic("laptop.json", {
        {"activeFanPreset", activeFanPreset_},
        {"calibration", {
            {"calibrated", calib_.calibrated},
            {"cpuMinRpm", calib_.cpuMinRpm},
            {"cpuMaxRpm", calib_.cpuMaxRpm},
            {"gpuMinRpm", calib_.gpuMinRpm},
            {"gpuMaxRpm", calib_.gpuMaxRpm}
        }},
        {"customFanPresets", customs}
    });
}

void ZephyrusG14Module::initialize(const std::string &configDir, EventEmitFn emitEvent) {
    store_ = std::make_unique<ConfigStore>(configDir);
    emitEvent_ = std::move(emitEvent);
    available_ = fs::exists("/sys/devices/platform/asus-nb-wmi");
    loadConfig();

    if (available_) {
        pollSystemState();
        pollFanCurves();
        pollTelemetry();
    }
}

void ZephyrusG14Module::pollSystemState() {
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

    std::string lim = readFileTrim("/sys/class/power_supply/BAT0/charge_control_end_threshold");
    if (!lim.empty()) {
        chargeLimit_ = std::clamp(std::atoi(lim.c_str()), 20, 100);
    }

    std::string gpu = runCmd("timeout 2 supergfxctl -g 2>/dev/null");
    while (!gpu.empty() && (gpu.back() == '\n' || gpu.back() == '\r' || gpu.back() == ' ')) gpu.pop_back();
    if (!gpu.empty()) gpuMode_ = gpu;

    std::string led = runCmd("asusctl leds get 2>/dev/null");
    if (led.find("Off") != std::string::npos) backlightLevel_ = "off";
    else if (led.find("Low") != std::string::npos) backlightLevel_ = "low";
    else if (led.find("Med") != std::string::npos) backlightLevel_ = "med";
    else if (led.find("High") != std::string::npos) backlightLevel_ = "high";
}

void ZephyrusG14Module::pollFanCurves() {
    std::string out = runCmd("asusctl fan-curve --mod-profile " + profileToAsusArg(profile_) + " 2>/dev/null");
    if (out.empty()) return;
    std::lock_guard<std::mutex> lk(mtx_);
    parseBlock(out, "CPU", cpuCurve_);
    parseBlock(out, "GPU", gpuCurve_);
}

void ZephyrusG14Module::pollTelemetry() {
    std::error_code ec;
    double cpuT = cpuTempC_, gpuT = gpuTempC_, pwr = powerW_;
    int cpuRpm = cpuFanRpm_, gpuRpm = gpuFanRpm_;

    for (const auto &entry : fs::directory_iterator("/sys/class/hwmon", ec)) {
        std::string name = readFileTrim(entry.path() / "name");
        if (name == "k10temp") {
            cpuT = readLongFile(entry.path() / "temp1_input") / 1000.0;
        } else if (name == "amdgpu") {
            gpuT = readLongFile(entry.path() / "temp1_input") / 1000.0;
            double p = readLongFile(entry.path() / "power1_average");
            if (p > 0.0) pwr = p / 1000000.0;
        } else if (name == "asus") {
            cpuRpm = static_cast<int>(readLongFile(entry.path() / "fan1_input"));
            gpuRpm = static_cast<int>(readLongFile(entry.path() / "fan2_input"));
        }
    }

    std::string cap = readFileTrim("/sys/class/power_supply/BAT0/capacity");
    std::string st = readFileTrim("/sys/class/power_supply/BAT0/status");
    double batW = readLongFile("/sys/class/power_supply/BAT0/power_now") / 1000000.0;
    if (batW > 0.1) pwr = batW;

    std::lock_guard<std::mutex> lk(mtx_);
    cpuTempC_ = cpuT;
    gpuTempC_ = gpuT;
    cpuFanRpm_ = cpuRpm;
    gpuFanRpm_ = gpuRpm;
    powerW_ = pwr;
    if (!cap.empty()) batteryPct_ = std::clamp(std::atoi(cap.c_str()), 0, 100);
    if (!st.empty()) batteryStatus_ = st;
}

void ZephyrusG14Module::applyCurveToAsusctl(const std::string &asusProf, const std::string &fan,
                                            bool enabled, const std::array<FanCurvePoint, 8> &pts) {
    std::ostringstream oss;
    for (size_t i = 0; i < 8; ++i) {
        if (i > 0) oss << ",";
        oss << pts[i].tempC << "c:" << pts[i].speedPct << "%";
    }
    // asusctl v6 requires --data and --enable-fan-curve(s) as separate invocations
    // so the kernel hwmon asus_custom_fan_curve pwm*_enable actually flips to 1.
    std::string cmdData = "asusctl fan-curve --mod-profile " + asusProf +
                          " --fan " + fan +
                          " --data '" + oss.str() + "' >/dev/null 2>&1";
    (void)system(cmdData.c_str());

    std::string cmdEnable = "asusctl fan-curve --mod-profile " + asusProf +
                            " --fan " + fan +
                            " --enable-fan-curve " + (enabled ? "true" : "false") +
                            " >/dev/null 2>&1";
    (void)system(cmdEnable.c_str());

    if (enabled) {
        std::string cmdAll = "asusctl fan-curve --mod-profile " + asusProf +
                             " --enable-fan-curves true >/dev/null 2>&1";
        (void)system(cmdAll.c_str());
    }
}

void ZephyrusG14Module::startCalibration() {
    if (calibrating_.exchange(true)) return;
    if (calibThread_.joinable()) calibThread_.join();

    calibThread_ = std::thread([this]() {
        pollSystemState();
        pollFanCurves();

        std::string savedProfile;
        FanCurveState savedCpu, savedGpu;
        {
            std::lock_guard<std::mutex> lk(mtx_);
            savedProfile = profileToAsusArg(profile_);
            savedCpu = cpuCurve_;
            savedGpu = gpuCurve_;
            calibStatus_ = "Step 1/2: Spinning fans down to 0% (waiting for RPM to settle)...";
        }
        emitState();

        // Use Performance profile during calibration so Quiet-mode EC ceilings don't cap max RPM
        if (savedProfile != "Performance") {
            (void)system("asusctl profile set Performance >/dev/null 2>&1");
            std::this_thread::sleep_for(std::chrono::milliseconds(400));
        }

        // Step 1: 0% across all 8 points — wait until both fans settle (or hit 0 RPM), up to 20s
        std::array<FanCurvePoint, 8> zeroPts{{{20,0},{30,0},{40,0},{50,0},{60,0},{70,0},{80,0},{98,0}}};
        applyCurveToAsusctl("Performance", "cpu", true, zeroPts);
        applyCurveToAsusctl("Performance", "gpu", true, zeroPts);

        int prev1 = -1, prev2 = -1;
        int stableCount = 0;
        int minCpu = 0, minGpu = 0;
        for (int sec = 1; sec <= 20; ++sec) {
            std::this_thread::sleep_for(std::chrono::seconds(1));
            pollTelemetry();
            auto [r1, r2] = readLiveFanRpms();
            minCpu = r1;
            minGpu = r2;
            {
                std::lock_guard<std::mutex> lk(mtx_);
                calibStatus_ = "Step 1/2 (0%): CPU " + std::to_string(r1) +
                               " RPM · GPU " + std::to_string(r2) + " RPM (" + std::to_string(sec) + "s)";
            }
            emitState();
            if (r1 == 0 && r2 == 0) break;
            if (sec >= 4 && prev1 >= 0 && std::abs(r1 - prev1) <= 100 && std::abs(r2 - prev2) <= 100) {
                if (++stableCount >= 3) break;
            } else {
                stableCount = 0;
            }
            prev1 = r1;
            prev2 = r2;
        }

        // Step 2: 100% across all 8 points — wait until both fans plateau at true peak RPM, up to 35s
        std::array<FanCurvePoint, 8> maxPts{{{20,100},{30,100},{40,100},{50,100},{60,100},{70,100},{80,100},{98,100}}};
        applyCurveToAsusctl("Performance", "cpu", true, maxPts);
        applyCurveToAsusctl("Performance", "gpu", true, maxPts);

        int maxCpu = 0, maxGpu = 0;
        int plateauCount = 0;
        for (int sec = 1; sec <= 35; ++sec) {
            std::this_thread::sleep_for(std::chrono::seconds(1));
            pollTelemetry();
            auto [r1, r2] = readLiveFanRpms();
            bool grew = false;
            if (r1 > maxCpu + 50) { maxCpu = r1; grew = true; }
            else if (r1 > maxCpu) { maxCpu = r1; }
            if (r2 > maxGpu + 50) { maxGpu = r2; grew = true; }
            else if (r2 > maxGpu) { maxGpu = r2; }

            {
                std::lock_guard<std::mutex> lk(mtx_);
                calibStatus_ = "Step 2/2 (100%): CPU " + std::to_string(r1) +
                               " RPM · GPU " + std::to_string(r2) + " RPM (" + std::to_string(sec) + "s)";
            }
            emitState();

            // Require at least 8s of ramp-up and >3500 RPM before accepting a 4s plateau
            if (sec >= 8 && maxCpu >= 3500 && maxGpu >= 3500 && !grew) {
                if (++plateauCount >= 4) break;
            } else {
                plateauCount = 0;
            }
        }

        // Step 3: Restore original profile & fan curves cleanly
        (void)system("asusctl fan-curve --mod-profile Performance --enable-fan-curves false >/dev/null 2>&1");
        if (savedProfile != "Performance") {
            std::string cmdProf = "asusctl profile set " + savedProfile + " >/dev/null 2>&1";
            (void)system(cmdProf.c_str());
            std::this_thread::sleep_for(std::chrono::milliseconds(300));
        }
        applyCurveToAsusctl(savedProfile, "cpu", savedCpu.enabled, savedCpu.points);
        applyCurveToAsusctl(savedProfile, "gpu", savedGpu.enabled, savedGpu.points);
        if (!savedCpu.enabled && !savedGpu.enabled) {
            std::string cmdOff = "asusctl fan-curve --mod-profile " + savedProfile +
                                 " --enable-fan-curves false >/dev/null 2>&1";
            (void)system(cmdOff.c_str());
        }

        {
            std::lock_guard<std::mutex> lk(mtx_);
            calib_.calibrated = true;
            calib_.cpuMinRpm = minCpu;
            calib_.cpuMaxRpm = std::max(maxCpu, 1000);
            calib_.gpuMinRpm = minGpu;
            calib_.gpuMaxRpm = std::max(maxGpu, 1000);
            calibStatus_ = "Calibrated: CPU " + std::to_string(calib_.cpuMinRpm) + "-" +
                           std::to_string(calib_.cpuMaxRpm) + " RPM | GPU " +
                           std::to_string(calib_.gpuMinRpm) + "-" +
                           std::to_string(calib_.gpuMaxRpm) + " RPM";
            saveConfig();
        }
        calibrating_ = false;
        pollSystemState();
        pollFanCurves();
        pollTelemetry();
        emitState();
    });
}

void ZephyrusG14Module::emitState() {
    if (emitEvent_) emitEvent_("laptop", getStatus());
}

nlohmann::json ZephyrusG14Module::getStatus() const {
    std::lock_guard<std::mutex> lk(mtx_);
    nlohmann::json customPresets = nlohmann::json::object();
    for (const auto &kv : customFanPresets_) {
        customPresets[kv.first] = pointsToJson(kv.second);
    }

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
        {"activeFanPreset", activeFanPreset_},
        {"customFanPresets", customPresets},
        {"fanCalibration", {
            {"calibrated", calib_.calibrated},
            {"calibrating", calibrating_.load()},
            {"status", calibStatus_},
            {"cpuMinRpm", calib_.cpuMinRpm},
            {"cpuMaxRpm", calib_.cpuMaxRpm},
            {"gpuMinRpm", calib_.gpuMinRpm},
            {"gpuMaxRpm", calib_.gpuMaxRpm}
        }},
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

    double prevCpu = 0.0;
    int prevFan = 0;
    {
        std::lock_guard<std::mutex> lk(mtx_);
        prevCpu = cpuTempC_;
        prevFan = cpuFanRpm_;
    }
    pollTelemetry();
    double curCpu = 0.0;
    int curFan = 0;
    {
        std::lock_guard<std::mutex> lk(mtx_);
        curCpu = cpuTempC_;
        curFan = cpuFanRpm_;
    }
    if (calibrating_.load() || std::fabs(curCpu - prevCpu) >= 1.0 || std::abs(curFan - prevFan) >= 100) {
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

    if (method == "laptop.calibrateFans") {
        startCalibration();
        result = getStatus();
        return true;
    }

    if (method == "laptop.applyFanPreset") {
        std::string name = params.value("name", std::string());
        std::string fan = params.value("fan", std::string("both"));
        std::array<FanCurvePoint, 8> pts;
        bool found = builtinFanPreset(name, pts);
        if (!found) {
            std::lock_guard<std::mutex> lk(mtx_);
            auto it = customFanPresets_.find(name);
            if (it != customFanPresets_.end()) {
                pts = it->second;
                found = true;
            }
        }
        if (!found) {
            errCode = RPC_INVALID_PARAMS;
            errMsg = "Unknown fan preset: " + name;
            return true;
        }

        std::string asusProf = profileToAsusArg(profile_);
        if (fan == "both" || fan == "cpu") applyCurveToAsusctl(asusProf, "cpu", true, pts);
        if (fan == "both" || fan == "gpu") applyCurveToAsusctl(asusProf, "gpu", true, pts);

        {
            std::lock_guard<std::mutex> lk(mtx_);
            activeFanPreset_ = name;
            saveConfig();
        }
        pollFanCurves();
        emitState();
        result = getStatus();
        return true;
    }

    if (method == "laptop.saveFanPreset") {
        std::string name = params.value("name", std::string());
        if (name.empty() || name == "quiet" || name == "balanced" || name == "aggressive") {
            errCode = RPC_INVALID_PARAMS;
            errMsg = "Provide a non-empty custom preset name (cannot overwrite built-ins)";
            return true;
        }
        std::array<FanCurvePoint, 8> pts;
        if (!params.contains("points") || !jsonToPoints(params["points"], pts)) {
            errCode = RPC_INVALID_PARAMS;
            errMsg = "points must be an array of 8 [tempC, speedPct] pairs";
            return true;
        }
        {
            std::lock_guard<std::mutex> lk(mtx_);
            customFanPresets_[name] = pts;
            activeFanPreset_ = name;
            saveConfig();
        }
        std::string fan = params.value("fan", std::string("cpu"));
        std::string asusProf = profileToAsusArg(profile_);
        if (fan == "both" || fan == "cpu") applyCurveToAsusctl(asusProf, "cpu", true, pts);
        if (fan == "both" || fan == "gpu") applyCurveToAsusctl(asusProf, "gpu", true, pts);
        pollFanCurves();
        emitState();
        result = getStatus();
        return true;
    }

    if (method == "laptop.deleteFanPreset") {
        std::string name = params.value("name", std::string());
        {
            std::lock_guard<std::mutex> lk(mtx_);
            customFanPresets_.erase(name);
            if (activeFanPreset_ == name) activeFanPreset_ = "balanced";
            saveConfig();
        }
        emitState();
        result = getStatus();
        return true;
    }

    if (method == "laptop.setFanCurve") {
        if (params.value("reset", false)) {
            (void)system("asusctl fan-curve --default >/dev/null 2>&1");
            {
                std::lock_guard<std::mutex> lk(mtx_);
                activeFanPreset_ = "balanced";
                saveConfig();
            }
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
        if (dataStr.empty() && params.contains("points")) {
            std::array<FanCurvePoint, 8> pts;
            if (jsonToPoints(params["points"], pts)) {
                applyCurveToAsusctl(asusProf, fan, enabled, pts);
            }
        } else {
            std::string cmd = "asusctl fan-curve --mod-profile " + asusProf +
                              " --fan " + fan +
                              " --enable-fan-curve " + (enabled ? "true" : "false");
            if (!dataStr.empty()) cmd += " --data '" + dataStr + "'";
            cmd += " >/dev/null 2>&1";
            (void)system(cmd.c_str());
        }

        if (params.contains("presetName") && params["presetName"].is_string()) {
            std::lock_guard<std::mutex> lk(mtx_);
            activeFanPreset_ = params["presetName"].get<std::string>();
            saveConfig();
        }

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
