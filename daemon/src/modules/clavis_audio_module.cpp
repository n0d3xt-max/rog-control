#include "clavis_audio_module.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <limits.h>
#include <regex>
#include <signal.h>
#include <sstream>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "../../../common/ipc_protocol.h"

namespace fs = std::filesystem;

namespace rog {

namespace {

std::string runCmdOutput(const std::string &cmd) {
    FILE *p = popen(cmd.c_str(), "r");
    if (!p) return {};
    std::string out;
    char buf[512];
    while (fgets(buf, sizeof(buf), p)) out += buf;
    pclose(p);
    return out;
}

bool isValidRate(int r) {
    return r == 44100 || r == 48000 || r == 88200 || r == 96000 ||
           r == 176400 || r == 192000 || r == 352800 || r == 384000;
}

bool fileExists(const std::string &p) {
    struct stat st{};
    return stat(p.c_str(), &st) == 0;
}

} // namespace

ClavisAudioModule::ClavisAudioModule() = default;

ClavisAudioModule::~ClavisAudioModule() {
    shutdown();
}

void ClavisAudioModule::initialize(const std::string &configDir, EventEmitFn emitEvent) {
    store_ = std::make_unique<ConfigStore>(configDir);
    emitEvent_ = std::move(emitEvent);
    rnnoiseAvailable_ = fileExists("/usr/lib/ladspa/librnnoise_ladspa.so") ||
                        fileExists("/usr/local/lib/ladspa/librnnoise_ladspa.so");
    loadConfig();

    alsaCard_ = findClavisAlsaCard();
    physicalSink_ = findClavisPhysicalSink();
    connected_ = (alsaCard_ >= 0 || !physicalSink_.empty() || !ClavisHidLed::findHidrawNode().empty());

    if (connected_) {
        pollHardwareTelemetry();
        pollMicAlsaState();
        applyRgb(false);
        if (!physicalSink_.empty()) {
            startBridge();
        }
        if (micAncLevel_ != "off") {
            setMicAnc(micAncLevel_);
        }
    }
}

void ClavisAudioModule::shutdown() {
    stopRnnoiseFilter();
    stopBridge();
}

void ClavisAudioModule::loadConfig() {
    nlohmann::json j;
    if (!store_ || !store_->load("clavis.json", j)) return;

    bitDepth_ = j.value("bitDepth", 32);
    if (bitDepth_ != 16 && bitDepth_ != 24 && bitDepth_ != 32) bitDepth_ = 32;
    sampleRate_ = j.value("sampleRate", 48000);
    if (!isValidRate(sampleRate_)) sampleRate_ = 48000;
    bypass_ = j.value("bypass", false);
    activePreset_ = j.value("preset", std::string("music"));

    dsp_.eqEnabled = j.value("eqEnabled", true);
    if (j.contains("eq") && j["eq"].is_array() && j["eq"].size() == 10) {
        for (size_t i = 0; i < 10; ++i) {
            dsp_.eq[i] = std::clamp(j["eq"][i].get<double>(), -12.0, 12.0);
        }
    }
    dsp_.surroundEnabled = j.value("surround", false);
    dsp_.bassEnabled = j.value("bassEnabled", true);
    dsp_.bassAmount = std::clamp(j.value("bassAmount", 35), 0, 100);
    dsp_.reverbEnabled = j.value("reverbEnabled", false);
    dsp_.reverbRoom = std::clamp(j.value("reverbRoom", 2), 0, 4);
    dsp_.voiceClarity = std::clamp(j.value("voiceClarity", 0), 0, 100);
    dsp_.limiterEnabled = j.value("limiter", true);
    dsp_.preampDb = std::clamp(j.value("preampDb", 0.0), -18.0, 6.0);

    micAncLevel_ = j.value("micAncLevel", std::string("off"));

    if (j.contains("rgb") && j["rgb"].is_object()) {
        const auto &r = j["rgb"];
        rgbMode_ = auraModeFromString(r.value("mode", std::string("static")));
        hexToRgb(r.value("color", std::string("#FF0040")), rgbR_, rgbG_, rgbB_);
        rgbBrightness_ = std::clamp(r.value("brightness", 100), 0, 100);
        rgbSpeed_ = std::clamp(r.value("speed", 50), 0, 100);
    }

    if (j.contains("customProfiles") && j["customProfiles"].is_object()) {
        for (auto it = j["customProfiles"].begin(); it != j["customProfiles"].end(); ++it) {
            const auto &p = it.value();
            ClavisProfile cp;
            cp.eqEnabled = p.value("eqEnabled", true);
            if (p.contains("eq") && p["eq"].is_array() && p["eq"].size() == 10) {
                for (size_t i = 0; i < 10; ++i) cp.eq[i] = p["eq"][i].get<double>();
            }
            cp.surroundEnabled = p.value("surround", false);
            cp.bassEnabled = p.value("bassEnabled", true);
            cp.bassAmount = p.value("bassAmount", 35);
            cp.reverbEnabled = p.value("reverbEnabled", false);
            cp.reverbRoom = p.value("reverbRoom", 2);
            cp.voiceClarity = p.value("voiceClarity", 0);
            cp.limiterEnabled = p.value("limiter", true);
            cp.preampDb = p.value("preampDb", 0.0);
            customProfiles_[it.key()] = cp;
        }
    }
}

void ClavisAudioModule::saveConfig() const {
    if (!store_) return;
    nlohmann::json eqArr = nlohmann::json::array();
    for (double v : dsp_.eq) eqArr.push_back(v);

    nlohmann::json customs = nlohmann::json::object();
    for (const auto &kv : customProfiles_) {
        nlohmann::json ceq = nlohmann::json::array();
        for (double v : kv.second.eq) ceq.push_back(v);
        customs[kv.first] = {
            {"eqEnabled", kv.second.eqEnabled},
            {"eq", ceq},
            {"surround", kv.second.surroundEnabled},
            {"bassEnabled", kv.second.bassEnabled},
            {"bassAmount", kv.second.bassAmount},
            {"reverbEnabled", kv.second.reverbEnabled},
            {"reverbRoom", kv.second.reverbRoom},
            {"voiceClarity", kv.second.voiceClarity},
            {"limiter", kv.second.limiterEnabled},
            {"preampDb", kv.second.preampDb}
        };
    }

    nlohmann::json j = {
        {"bitDepth", bitDepth_},
        {"sampleRate", sampleRate_},
        {"bypass", bypass_},
        {"preset", activePreset_},
        {"eqEnabled", dsp_.eqEnabled},
        {"eq", eqArr},
        {"surround", dsp_.surroundEnabled},
        {"bassEnabled", dsp_.bassEnabled},
        {"bassAmount", dsp_.bassAmount},
        {"reverbEnabled", dsp_.reverbEnabled},
        {"reverbRoom", dsp_.reverbRoom},
        {"voiceClarity", dsp_.voiceClarity},
        {"limiter", dsp_.limiterEnabled},
        {"preampDb", dsp_.preampDb},
        {"micAncLevel", micAncLevel_},
        {"rgb", {
            {"mode", auraModeToString(rgbMode_)},
            {"color", rgbToHex(rgbR_, rgbG_, rgbB_)},
            {"brightness", rgbBrightness_},
            {"speed", rgbSpeed_}
        }},
        {"customProfiles", customs}
    };
    store_->saveAtomic("clavis.json", j);
}

void ClavisAudioModule::emitState() {
    if (emitEvent_) emitEvent_("clavis", getStatus());
}

nlohmann::json ClavisAudioModule::getStatus() const {
    nlohmann::json eqArr = nlohmann::json::array();
    for (double v : dsp_.eq) eqArr.push_back(v);

    nlohmann::json customNames = nlohmann::json::array();
    for (const auto &kv : customProfiles_) customNames.push_back(kv.first);

    return {
        {"connected", connected_},
        {"bridgeRunning", bridgeRunning_},
        {"physicalSink", physicalSink_},
        {"alsaCard", alsaCard_},
        {"bitDepth", bitDepth_},
        {"sampleRate", sampleRate_},
        {"bypass", bypass_},
        {"preset", activePreset_},
        {"customProfiles", customNames},
        {"eqEnabled", dsp_.eqEnabled},
        {"eq", eqArr},
        {"surround", dsp_.surroundEnabled},
        {"bassEnabled", dsp_.bassEnabled},
        {"bassAmount", dsp_.bassAmount},
        {"reverbEnabled", dsp_.reverbEnabled},
        {"reverbRoom", dsp_.reverbRoom},
        {"voiceClarity", dsp_.voiceClarity},
        {"limiter", dsp_.limiterEnabled},
        {"preampDb", dsp_.preampDb},
        {"micMuted", micMuted_},
        {"micVolume", micVolume_},
        {"micAncLevel", micAncLevel_},
        {"rnnoiseAvailable", rnnoiseAvailable_},
        {"rgb", {
            {"mode", auraModeToString(rgbMode_)},
            {"color", rgbToHex(rgbR_, rgbG_, rgbB_)},
            {"brightness", rgbBrightness_},
            {"speed", rgbSpeed_}
        }},
        {"telemetry", {
            {"running", hwRunning_},
            {"altset", hwAltset_},
            {"rateHz", hwRateHz_},
            {"packetSize", hwPacketSize_},
            {"text", hwStatusText_}
        }}
    };
}

std::string ClavisAudioModule::findClavisPhysicalSink() const {
    // Strictly target ROG Clavis USB sink; never touch alsa_output.pci-* or virtual sinks
    std::string out = runCmdOutput("pactl list short sinks 2>/dev/null");
    std::istringstream iss(out);
    std::string line;
    while (std::getline(iss, line)) {
        std::istringstream ls(line);
        std::string id, name;
        if (!(ls >> id >> name)) continue;
        if (name.find("savitech_3dar") != std::string::npos ||
            name.find("easyeffects") != std::string::npos) {
            continue;
        }
        if (name.find("alsa_output.usb-Asus_ROG_CLAVIS") != std::string::npos ||
            name.find("ROG_CLAVIS") != std::string::npos) {
            return name;
        }
    }
    return {};
}

std::string ClavisAudioModule::findClavisCaptureSource() const {
    std::string out = runCmdOutput("pactl list short sources 2>/dev/null");
    std::istringstream iss(out);
    std::string line;
    while (std::getline(iss, line)) {
        std::istringstream ls(line);
        std::string id, name;
        if (!(ls >> id >> name)) continue;
        if (name.find(".monitor") != std::string::npos) continue;
        if (name.find("alsa_input.usb-Asus_ROG_CLAVIS") != std::string::npos ||
            name.find("ROG_CLAVIS") != std::string::npos) {
            return name;
        }
    }
    return {};
}

int ClavisAudioModule::findClavisAlsaCard() const {
    for (int card = 0; card < 8; ++card) {
        std::string path = "/proc/asound/card" + std::to_string(card) + "/stream0";
        std::ifstream f(path);
        if (!f.is_open()) continue;
        std::string content((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        if (content.find("ROG CLAVIS") != std::string::npos) {
            return card;
        }
    }
    return -1;
}

void ClavisAudioModule::pollHardwareTelemetry() {
    alsaCard_ = findClavisAlsaCard();
    if (alsaCard_ < 0) {
        hwRunning_ = false;
        hwAltset_ = 0;
        hwRateHz_ = 0.0;
        hwPacketSize_ = 0;
        hwStatusText_ = "ROG Clavis disconnected";
        return;
    }

    std::string path = "/proc/asound/card" + std::to_string(alsaCard_) + "/stream0";
    std::ifstream f(path);
    if (!f.is_open()) return;
    std::string content((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());

    // Parse only the Playback: block
    auto pbPos = content.find("Playback:");
    auto capPos = content.find("Capture:");
    std::string pb = (pbPos != std::string::npos)
        ? content.substr(pbPos, (capPos != std::string::npos && capPos > pbPos) ? (capPos - pbPos) : std::string::npos)
        : content;

    hwRunning_ = (pb.find("Status: Running") != std::string::npos);

    std::smatch m;
    if (std::regex_search(pb, m, std::regex("Altset\\s*=\\s*(\\d+)"))) {
        hwAltset_ = std::stoi(m[1].str());
    } else {
        hwAltset_ = 0;
    }
    if (std::regex_search(pb, m, std::regex("Momentary freq\\s*=\\s*([0-9.]+)\\s*Hz"))) {
        hwRateHz_ = std::stod(m[1].str());
    } else {
        hwRateHz_ = 0.0;
    }
    if (std::regex_search(pb, m, std::regex("Packet Size\\s*=\\s*(\\d+)"))) {
        hwPacketSize_ = std::stoi(m[1].str());
    } else {
        hwPacketSize_ = 0;
    }

    if (hwRunning_) {
        const char *bitsStr = (hwAltset_ == 1) ? "16-bit S16_LE"
                            : (hwAltset_ == 2) ? "24-bit S24_3LE"
                            : (hwAltset_ == 3) ? "32-bit S32_LE" : "Unknown";
        char buf[192];
        snprintf(buf, sizeof(buf), "LIVE  |  Altset %d (%s)  |  %.1f kHz  |  Packet %d B",
                 hwAltset_, bitsStr, hwRateHz_ / 1000.0, hwPacketSize_);
        hwStatusText_ = buf;
    } else {
        hwStatusText_ = "IDLE (DAC standby)  |  Target: " + std::to_string(bitDepth_) +
                        "-bit / " + std::to_string(sampleRate_ / 1000) + " kHz";
    }
}

void ClavisAudioModule::pollMicAlsaState() {
    if (alsaCard_ < 0) return;
    std::string out = runCmdOutput("amixer -c " + std::to_string(alsaCard_) + " get Mic 2>/dev/null");
    if (out.empty()) return;
    micMuted_ = (out.find("[off]") != std::string::npos);
    std::smatch m;
    if (std::regex_search(out, m, std::regex("\\[(\\d+)%\\]"))) {
        micVolume_ = std::clamp(std::stoi(m[1].str()), 0, 100);
    }
}

std::string ClavisAudioModule::resolveBridgeBinary() const {
    if (const char *env = std::getenv("ROG_SAVITECH_LIVE"); env && *env && fileExists(env)) {
        return env;
    }
    char selfBuf[PATH_MAX]{};
    ssize_t n = readlink("/proc/self/exe", selfBuf, sizeof(selfBuf) - 1);
    std::string selfDir = ".";
    if (n > 0) {
        selfBuf[n] = '\0';
        std::string s(selfBuf);
        auto slash = s.rfind('/');
        if (slash != std::string::npos) selfDir = s.substr(0, slash);
    }
    const std::vector<std::string> candidates = {
        selfDir + "/savitech_live",
        selfDir + "/../savitech/savitech_live",
        "/usr/lib/rog-control/savitech/savitech_live",
        "/usr/local/lib/rog-control/savitech/savitech_live"
    };
    for (const auto &c : candidates) {
        if (fileExists(c)) return c;
    }
    return {};
}

bool ClavisAudioModule::startBridge() {
    if (bridgeRunning_) return true;
    physicalSink_ = findClavisPhysicalSink();
    if (physicalSink_.empty()) return false;

    std::string bin = resolveBridgeBinary();
    if (bin.empty()) {
        fprintf(stderr, "[clavis] savitech_live binary not found!\n");
        return false;
    }

    int pipefd[2];
    if (pipe(pipefd) != 0) return false;

    pid_t pid = fork();
    if (pid < 0) {
        close(pipefd[0]);
        close(pipefd[1]);
        return false;
    }
    if (pid == 0) {
        close(pipefd[1]);
        dup2(pipefd[0], STDIN_FILENO);
        close(pipefd[0]);
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) {
            dup2(devnull, STDOUT_FILENO);
            close(devnull);
        }
        std::string rateStr = std::to_string(sampleRate_);
        std::string bitsStr = std::to_string(bitDepth_);
        execl(bin.c_str(), bin.c_str(), physicalSink_.c_str(), rateStr.c_str(), bitsStr.c_str(), (char *)nullptr);
        _exit(127);
    }

    close(pipefd[0]);
    bridgePid_ = pid;
    bridgeStdinFd_ = pipefd[1];
    bridgeRunning_ = true;

    // Wait briefly for Wine worker + virtual sink initialization, then sync state and route
    usleep(600000);
    syncAllStateToBridge();
    setAsDefaultOutput();
    return true;
}

void ClavisAudioModule::stopBridge() {
    pendingPin_ = false;
    if (bridgeStdinFd_ >= 0) {
        const char *q = "quit\n";
        (void)write(bridgeStdinFd_, q, std::strlen(q));
        close(bridgeStdinFd_);
        bridgeStdinFd_ = -1;
    }
    if (bridgePid_ > 0) {
        int status = 0;
        for (int i = 0; i < 30; ++i) {
            pid_t r = waitpid(bridgePid_, &status, WNOHANG);
            if (r == bridgePid_) {
                bridgePid_ = -1;
                break;
            }
            usleep(50000);
        }
        if (bridgePid_ > 0) {
            kill(bridgePid_, SIGTERM);
            usleep(100000);
            if (waitpid(bridgePid_, &status, WNOHANG) != bridgePid_) {
                kill(bridgePid_, SIGKILL);
                waitpid(bridgePid_, &status, 0);
            }
            bridgePid_ = -1;
        }
    }
    bridgeRunning_ = false;
}

bool ClavisAudioModule::sendBridgeCmd(const std::string &cmd) {
    if (!bridgeRunning_ || bridgeStdinFd_ < 0) return false;
    std::string line = cmd + "\n";
    ssize_t w = write(bridgeStdinFd_, line.data(), line.size());
    return w == static_cast<ssize_t>(line.size());
}

void ClavisAudioModule::syncAllStateToBridge() {
    if (!bridgeRunning_) return;
    sendBridgeCmd(std::string("limiter ") + (dsp_.limiterEnabled ? "on" : "off"));
    char buf[64];
    snprintf(buf, sizeof(buf), "preamp %.1f", dsp_.preampDb);
    sendBridgeCmd(buf);
    for (int i = 0; i < 10; ++i) {
        snprintf(buf, sizeof(buf), "eq %d %.1f", i, dsp_.eq[i]);
        sendBridgeCmd(buf);
    }
    sendBridgeCmd(std::string("eq ") + (dsp_.eqEnabled ? "on" : "off"));
    sendBridgeCmd(std::string("surround ") + (dsp_.surroundEnabled ? "on" : "off"));
    if (dsp_.bassEnabled) {
        sendBridgeCmd("bass " + std::to_string(dsp_.bassAmount));
    } else {
        sendBridgeCmd("bass off");
    }
    if (dsp_.reverbEnabled) {
        sendBridgeCmd("reverb " + std::to_string(dsp_.reverbRoom));
    } else {
        sendBridgeCmd("reverb off");
    }
    sendBridgeCmd("voice " + std::to_string(dsp_.voiceClarity));
    sendBridgeCmd(std::string("bypass ") + (bypass_ ? "on" : "off"));
}

void ClavisAudioModule::setAsDefaultOutput() {
    if (!bridgeRunning_ || physicalSink_.empty()) return;
    // Set savitech_3dar as default sink, move active app streams (excluding bridge & easyeffects),
    // and schedule 200 ms re-pin of Savitech 3DAR Bridge to physical Clavis sink.
    (void)system("pactl set-default-sink savitech_3dar 2>/dev/null");
    std::string inputs = runCmdOutput("pactl list sink-inputs 2>/dev/null");
    std::istringstream iss(inputs);
    std::string line;
    int currentId = -1;
    bool skip = false;
    auto flushMove = [&]() {
        if (currentId >= 0 && !skip) {
            std::string cmd = "pactl move-sink-input " + std::to_string(currentId) + " savitech_3dar 2>/dev/null";
            (void)system(cmd.c_str());
        }
    };
    while (std::getline(iss, line)) {
        if (line.rfind("Sink Input #", 0) == 0) {
            flushMove();
            currentId = std::atoi(line.c_str() + 12);
            skip = false;
        } else if (line.find("Savitech 3DAR Bridge") != std::string::npos ||
                   line.find("easyeffects") != std::string::npos ||
                   line.find("Easy Effects") != std::string::npos) {
            skip = true;
        }
    }
    flushMove();

    pendingPin_ = true;
    pinAt_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(200);
}

void ClavisAudioModule::pinBridgeToPhysicalSink() {
    if (physicalSink_.empty()) return;
    std::string inputs = runCmdOutput("pactl list sink-inputs 2>/dev/null");
    std::istringstream iss(inputs);
    std::string line;
    int currentId = -1;
    bool isBridge = false;
    auto flushPin = [&]() {
        if (currentId >= 0 && isBridge) {
            std::string cmd = "pactl move-sink-input " + std::to_string(currentId) + " '" + physicalSink_ + "' 2>/dev/null";
            (void)system(cmd.c_str());
        }
    };
    while (std::getline(iss, line)) {
        if (line.rfind("Sink Input #", 0) == 0) {
            flushPin();
            currentId = std::atoi(line.c_str() + 12);
            isBridge = false;
        } else if (line.find("Savitech 3DAR Bridge") != std::string::npos) {
            isBridge = true;
        }
    }
    flushPin();
}

bool ClavisAudioModule::applyPreset(const std::string &name) {
    auto it = customProfiles_.find(name);
    if (it != customProfiles_.end()) {
        dsp_ = it->second;
        activePreset_ = name;
        syncAllStateToBridge();
        saveConfig();
        emitState();
        return true;
    }

    if (name == "flat") {
        dsp_.eq = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        dsp_.eqEnabled = true; dsp_.surroundEnabled = false;
        dsp_.bassEnabled = false; dsp_.bassAmount = 0;
        dsp_.reverbEnabled = false;
    } else if (name == "music") {
        dsp_.eq = {3.0, 2.5, 1.0, 0.0, -0.5, 0.5, 1.5, 2.5, 3.5, 3.0};
        dsp_.eqEnabled = true; dsp_.surroundEnabled = false;
        dsp_.bassEnabled = true; dsp_.bassAmount = 35;
        dsp_.reverbEnabled = false;
    } else if (name == "gaming") {
        dsp_.eq = {4.0, 3.0, 1.0, -1.0, 0.0, 1.5, 3.0, 4.0, 3.5, 2.0};
        dsp_.eqEnabled = true; dsp_.surroundEnabled = true;
        dsp_.bassEnabled = true; dsp_.bassAmount = 40;
        dsp_.reverbEnabled = false;
    } else if (name == "fps") {
        dsp_.eq = {-2.0, -1.0, 0.0, 1.0, 2.0, 3.5, 5.0, 5.5, 4.0, 2.5};
        dsp_.eqEnabled = true; dsp_.surroundEnabled = true;
        dsp_.bassEnabled = false; dsp_.bassAmount = 0;
        dsp_.reverbEnabled = false;
    } else if (name == "movie") {
        dsp_.eq = {5.0, 4.0, 2.0, 0.0, 1.0, 2.0, 2.5, 2.0, 2.5, 2.0};
        dsp_.eqEnabled = true; dsp_.surroundEnabled = true;
        dsp_.bassEnabled = true; dsp_.bassAmount = 50;
        dsp_.reverbEnabled = true; dsp_.reverbRoom = 2;
    } else if (name == "bass") {
        dsp_.eq = {7.0, 6.0, 4.0, 2.0, 0.0, 0.0, 0.5, 1.0, 1.5, 1.0};
        dsp_.eqEnabled = true; dsp_.surroundEnabled = false;
        dsp_.bassEnabled = true; dsp_.bassAmount = 80;
        dsp_.reverbEnabled = false;
    } else if (name == "vocal") {
        dsp_.eq = {-2.0, -1.5, 0.0, 2.0, 4.0, 5.0, 4.0, 2.0, 0.5, 0.0};
        dsp_.eqEnabled = true; dsp_.surroundEnabled = false;
        dsp_.bassEnabled = false; dsp_.bassAmount = 0;
        dsp_.reverbEnabled = false;
    } else {
        return false;
    }

    activePreset_ = name;
    syncAllStateToBridge();
    saveConfig();
    emitState();
    return true;
}

void ClavisAudioModule::setMicMute(bool muted) {
    if (alsaCard_ < 0) alsaCard_ = findClavisAlsaCard();
    if (alsaCard_ >= 0) {
        std::string cmd = "amixer -c " + std::to_string(alsaCard_) + " set Mic " + (muted ? "nocap" : "cap") + " >/dev/null 2>&1";
        (void)system(cmd.c_str());
    }
    micMuted_ = muted;
    emitState();
}

void ClavisAudioModule::setMicVolume(int pct) {
    pct = std::clamp(pct, 0, 100);
    if (alsaCard_ < 0) alsaCard_ = findClavisAlsaCard();
    if (alsaCard_ >= 0) {
        std::string cmd = "amixer -c " + std::to_string(alsaCard_) + " set Mic " + std::to_string(pct) + "% >/dev/null 2>&1";
        (void)system(cmd.c_str());
    }
    micVolume_ = pct;
    emitState();
}

void ClavisAudioModule::setMicAnc(const std::string &level) {
    if (level != "off" && level != "low" && level != "medium" && level != "high") return;
    micAncLevel_ = level;

    // 1. Sync Clavis onboard hardware Intelligo AI Noise-Canceling chip over HID
    if (level == "off") {
        hidLed_.setHardwareAnc(false, 0);
        stopRnnoiseFilter();
    } else {
        int hwLvl = (level == "low") ? 0 : (level == "medium" ? 1 : 2);
        hidLed_.setHardwareAnc(true, hwLvl);

        // 2. Also launch PipeWire RNNoise LADSPA filter-chain if librnnoise_ladspa.so is installed
        if (rnnoiseAvailable_) {
            int vad = (level == "low") ? 50 : (level == "medium" ? 70 : 85);
            startRnnoiseFilter(vad);
        }
    }
    saveConfig();
    emitState();
}

void ClavisAudioModule::startRnnoiseFilter(int vadThreshold) {
    stopRnnoiseFilter();
    std::string capSrc = findClavisCaptureSource();
    if (capSrc.empty()) return;

    std::string plugin = fileExists("/usr/lib/ladspa/librnnoise_ladspa.so")
        ? "/usr/lib/ladspa/librnnoise_ladspa.so"
        : "/usr/local/lib/ladspa/librnnoise_ladspa.so";
    if (!fileExists(plugin)) return;

    const char *xdg = std::getenv("XDG_RUNTIME_DIR");
    rnnoiseConfPath_ = std::string(xdg ? xdg : "/tmp") + "/rog-clavis-rnnoise.conf";
    std::ofstream ofs(rnnoiseConfPath_);
    if (!ofs.is_open()) return;
    ofs << "context.modules = [\n"
        << "  { name = libpipewire-module-filter-chain\n"
        << "    args = {\n"
        << "      node.description = \"ROG Clavis AI Noise-Canceling Mic\"\n"
        << "      media.name       = \"ROG Clavis AI Noise-Canceling Mic\"\n"
        << "      filter.graph = {\n"
        << "        nodes = [{\n"
        << "          type   = ladspa\n"
        << "          name   = rnnoise\n"
        << "          plugin = \"" << plugin << "\"\n"
        << "          label  = noise_suppressor_mono\n"
        << "          control = { \"VAD Threshold (%)\" = " << vadThreshold << ".0 }\n"
        << "        }]\n"
        << "      }\n"
        << "      capture.props = {\n"
        << "        node.name      = \"rog_clavis_anc_in\"\n"
        << "        target.object  = \"" << capSrc << "\"\n"
        << "        node.passive   = true\n"
        << "        audio.rate     = 48000\n"
        << "        audio.channels = 1\n"
        << "      }\n"
        << "      playback.props = {\n"
        << "        node.name      = \"rog_clavis_anc_mic\"\n"
        << "        media.class    = Audio/Source\n"
        << "        audio.rate     = 48000\n"
        << "        audio.channels = 1\n"
        << "      }\n"
        << "    }\n"
        << "  }\n"
        << "]\n";
    ofs.close();

    pid_t pid = fork();
    if (pid == 0) {
        int devnull = open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            dup2(devnull, STDIN_FILENO);
            dup2(devnull, STDOUT_FILENO);
            dup2(devnull, STDERR_FILENO);
            close(devnull);
        }
        execlp("pipewire", "pipewire", "-c", rnnoiseConfPath_.c_str(), (char *)nullptr);
        _exit(127);
    }
    if (pid > 0) rnnoisePid_ = pid;
}

void ClavisAudioModule::stopRnnoiseFilter() {
    if (rnnoisePid_ > 0) {
        kill(rnnoisePid_, SIGTERM);
        int st = 0;
        waitpid(rnnoisePid_, &st, 0);
        rnnoisePid_ = -1;
    }
    if (!rnnoiseConfPath_.empty()) {
        unlink(rnnoiseConfPath_.c_str());
        rnnoiseConfPath_.clear();
    }
}

void ClavisAudioModule::applyRgb(bool saveToFlash) {
    if (!connected_) return;
    hidLed_.setRgb(rgbMode_, rgbR_, rgbG_, rgbB_, rgbBrightness_, saveToFlash);
}

void ClavisAudioModule::applyAuraSync(const AuraState &state) {
    rgbMode_ = state.mode;
    rgbR_ = state.r;
    rgbG_ = state.g;
    rgbB_ = state.b;
    rgbBrightness_ = state.brightness;
    rgbSpeed_ = state.speed;
    applyRgb(true);
    saveConfig();
    emitState();
}

void ClavisAudioModule::onHotplug(const std::string &action, uint16_t vid, uint16_t pid,
                                  const std::string &subsystem, const std::string &) {
    if (vid != VID_ASUS || (pid != PID_CLAVIS_MAIN && pid != PID_CLAVIS_ALT)) return;

    if (action == "add") {
        connected_ = true;
        if (subsystem == "hidraw") {
            applyRgb(false);
        } else if (subsystem == "usb") {
            // Wait briefly for ALSA/PipeWire node enumeration on USB plug-in
            usleep(400000);
            alsaCard_ = findClavisAlsaCard();
            physicalSink_ = findClavisPhysicalSink();
            if (!physicalSink_.empty() && !bridgeRunning_) {
                startBridge();
            }
            pollHardwareTelemetry();
            pollMicAlsaState();
            emitState();
        }
    } else if (action == "remove" && subsystem == "usb") {
        stopRnnoiseFilter();
        stopBridge();
        connected_ = false;
        alsaCard_ = -1;
        physicalSink_.clear();
        hwRunning_ = false;
        hwStatusText_ = "ROG Clavis disconnected";
        emitState();
    }
}

void ClavisAudioModule::onTick() {
    // Reap bridge if it exited unexpectedly
    if (bridgePid_ > 0) {
        int st = 0;
        if (waitpid(bridgePid_, &st, WNOHANG) == bridgePid_) {
            bridgePid_ = -1;
            if (bridgeStdinFd_ >= 0) {
                close(bridgeStdinFd_);
                bridgeStdinFd_ = -1;
            }
            bridgeRunning_ = false;
            emitState();
        }
    }

    // Execute scheduled 200 ms stream re-pin
    if (pendingPin_ && std::chrono::steady_clock::now() >= pinAt_) {
        pendingPin_ = false;
        pinBridgeToPhysicalSink();
    }

    // Self-heal USB hotplug even if udev remove lacked ID_VENDOR_ID:
    //  - If Clavis disappeared while bridge is running, stop bridge cleanly.
    //  - If Clavis is back, auto-start bridge or re-pin it if WirePlumber looped it into savitech_3dar.
    std::string liveSink = findClavisPhysicalSink();
    int liveCard = findClavisAlsaCard();
    bool nowConnected = (liveCard >= 0 || !liveSink.empty() || !ClavisHidLed::findHidrawNode().empty());

    if (!nowConnected && connected_) {
        stopRnnoiseFilter();
        stopBridge();
        connected_ = false;
        alsaCard_ = -1;
        physicalSink_.clear();
        hwRunning_ = false;
        hwStatusText_ = "ROG Clavis disconnected";
        emitState();
        return;
    }

    if (nowConnected) {
        connected_ = true;
        physicalSink_ = liveSink;
        if (!bridgeRunning_ && !physicalSink_.empty()) {
            startBridge();
            emitState();
        } else if (bridgeRunning_ && !physicalSink_.empty() && !hwRunning_) {
            // WirePlumber may have looped Savitech 3DAR Bridge into savitech_3dar after replug;
            // re-pin it to the physical Clavis sink whenever the DAC is idle while bridge is running.
            pinBridgeToPhysicalSink();
        }
    }

    // Refresh hardware telemetry & mic ALSA state
    bool prevRun = hwRunning_;
    int prevAlt = hwAltset_;
    double prevRate = hwRateHz_;
    bool prevMute = micMuted_;
    int prevVol = micVolume_;

    pollHardwareTelemetry();
    pollMicAlsaState();

    if (hwRunning_ != prevRun || hwAltset_ != prevAlt ||
        std::fabs(hwRateHz_ - prevRate) > 10.0 ||
        micMuted_ != prevMute || micVolume_ != prevVol) {
        emitState();
    }
}

bool ClavisAudioModule::handleRpc(const std::string &method,
                                  const nlohmann::json &params,
                                  nlohmann::json &result,
                                  int &errCode,
                                  std::string &errMsg) {
    if (method == "clavis.get") {
        pollHardwareTelemetry();
        pollMicAlsaState();
        result = getStatus();
        return true;
    }

    if (!connected_ && method != "clavis.saveProfile" && method != "clavis.deleteProfile") {
        errCode = RPC_DEVICE_OFFLINE;
        errMsg = "ASUS ROG Clavis is not connected";
        return true;
    }

    if (method == "clavis.setFormat") {
        int newBits = params.value("bitDepth", bitDepth_);
        int newRate = params.value("sampleRate", sampleRate_);
        if (newBits != 16 && newBits != 24 && newBits != 32) {
            errCode = RPC_INVALID_PARAMS;
            errMsg = "bitDepth must be 16, 24, or 32";
            return true;
        }
        if (!isValidRate(newRate)) {
            errCode = RPC_INVALID_PARAMS;
            errMsg = "sampleRate must be one of 44100, 48000, 88200, 96000, 176400, 192000, 352800, 384000";
            return true;
        }
        bool rateChanged = (newRate != sampleRate_);
        bool bitsChanged = (newBits != bitDepth_);
        bitDepth_ = newBits;
        sampleRate_ = newRate;

        if (rateChanged || !bridgeRunning_) {
            stopBridge();
            startBridge();
        } else if (bitsChanged) {
            // Live USB Altset switch without restarting Wine/worker!
            sendBridgeCmd("bitdepth " + std::to_string(bitDepth_));
        }
        saveConfig();
        pollHardwareTelemetry();
        emitState();
        result = getStatus();
        return true;
    }

    if (method == "clavis.setBypass") {
        bypass_ = params.value("enabled", !bypass_);
        sendBridgeCmd(std::string("bypass ") + (bypass_ ? "on" : "off"));
        saveConfig();
        emitState();
        result = getStatus();
        return true;
    }

    if (method == "clavis.setPreset") {
        std::string name = params.value("name", std::string());
        if (!applyPreset(name)) {
            errCode = RPC_INVALID_PARAMS;
            errMsg = "Unknown preset: " + name;
            return true;
        }
        result = getStatus();
        return true;
    }

    if (method == "clavis.setEq") {
        if (params.contains("enabled") && params["enabled"].is_boolean()) {
            dsp_.eqEnabled = params["enabled"].get<bool>();
            sendBridgeCmd(std::string("eq ") + (dsp_.eqEnabled ? "on" : "off"));
        }
        if (params.contains("band") && params.contains("gainDb")) {
            int band = params["band"].get<int>();
            double db = std::clamp(params["gainDb"].get<double>(), -12.0, 12.0);
            if (band < 0 || band > 9) {
                errCode = RPC_INVALID_PARAMS;
                errMsg = "band must be 0..9";
                return true;
            }
            dsp_.eq[band] = db;
            dsp_.eqEnabled = true;
            activePreset_ = "custom";
            char buf[64];
            snprintf(buf, sizeof(buf), "eq %d %.1f", band, db);
            sendBridgeCmd(buf);
        }
        if (params.contains("gains") && params["gains"].is_array() && params["gains"].size() == 10) {
            for (int i = 0; i < 10; ++i) {
                dsp_.eq[i] = std::clamp(params["gains"][i].get<double>(), -12.0, 12.0);
                char buf[64];
                snprintf(buf, sizeof(buf), "eq %d %.1f", i, dsp_.eq[i]);
                sendBridgeCmd(buf);
            }
            dsp_.eqEnabled = true;
            activePreset_ = "custom";
        }
        saveConfig();
        emitState();
        result = getStatus();
        return true;
    }

    if (method == "clavis.setDsp") {
        if (params.contains("surround")) {
            dsp_.surroundEnabled = params["surround"].get<bool>();
            sendBridgeCmd(std::string("surround ") + (dsp_.surroundEnabled ? "on" : "off"));
        }
        if (params.contains("bassEnabled")) {
            dsp_.bassEnabled = params["bassEnabled"].get<bool>();
            sendBridgeCmd(dsp_.bassEnabled ? ("bass " + std::to_string(dsp_.bassAmount)) : "bass off");
        }
        if (params.contains("bassAmount")) {
            dsp_.bassAmount = std::clamp(params["bassAmount"].get<int>(), 0, 100);
            dsp_.bassEnabled = (dsp_.bassAmount > 0);
            sendBridgeCmd("bass " + std::to_string(dsp_.bassAmount));
        }
        if (params.contains("reverbEnabled")) {
            dsp_.reverbEnabled = params["reverbEnabled"].get<bool>();
            sendBridgeCmd(dsp_.reverbEnabled ? ("reverb " + std::to_string(dsp_.reverbRoom)) : "reverb off");
        }
        if (params.contains("reverbRoom")) {
            dsp_.reverbRoom = std::clamp(params["reverbRoom"].get<int>(), 0, 4);
            dsp_.reverbEnabled = true;
            sendBridgeCmd("reverb " + std::to_string(dsp_.reverbRoom));
        }
        if (params.contains("voiceClarity")) {
            dsp_.voiceClarity = std::clamp(params["voiceClarity"].get<int>(), 0, 100);
            sendBridgeCmd("voice " + std::to_string(dsp_.voiceClarity));
        }
        if (params.contains("limiter")) {
            dsp_.limiterEnabled = params["limiter"].get<bool>();
            sendBridgeCmd(std::string("limiter ") + (dsp_.limiterEnabled ? "on" : "off"));
        }
        if (params.contains("preampDb")) {
            dsp_.preampDb = std::clamp(params["preampDb"].get<double>(), -18.0, 6.0);
            char buf[64];
            snprintf(buf, sizeof(buf), "preamp %.1f", dsp_.preampDb);
            sendBridgeCmd(buf);
        }
        saveConfig();
        emitState();
        result = getStatus();
        return true;
    }

    if (method == "clavis.setMic") {
        if (params.contains("muted") && params["muted"].is_boolean()) {
            setMicMute(params["muted"].get<bool>());
        }
        if (params.contains("volume") && params["volume"].is_number_integer()) {
            setMicVolume(params["volume"].get<int>());
        }
        if (params.contains("anc") && params["anc"].is_string()) {
            setMicAnc(params["anc"].get<std::string>());
        }
        result = getStatus();
        return true;
    }

    if (method == "clavis.setRgb") {
        if (params.contains("mode") && params["mode"].is_string()) {
            rgbMode_ = auraModeFromString(params["mode"].get<std::string>());
        }
        if (params.contains("color") && params["color"].is_string()) {
            hexToRgb(params["color"].get<std::string>(), rgbR_, rgbG_, rgbB_);
        }
        if (params.contains("brightness") && params["brightness"].is_number_integer()) {
            rgbBrightness_ = std::clamp(params["brightness"].get<int>(), 0, 100);
        }
        if (params.contains("speed") && params["speed"].is_number_integer()) {
            rgbSpeed_ = std::clamp(params["speed"].get<int>(), 0, 100);
        }
        bool saveFlash = params.value("save", true);
        applyRgb(saveFlash);
        saveConfig();
        emitState();
        result = getStatus();
        return true;
    }

    if (method == "clavis.setDefaultOutput") {
        setAsDefaultOutput();
        result = {{"ok", true}};
        return true;
    }

    if (method == "clavis.saveProfile") {
        std::string name = params.value("name", std::string());
        if (name.empty()) {
            errCode = RPC_INVALID_PARAMS;
            errMsg = "Profile name required";
            return true;
        }
        customProfiles_[name] = dsp_;
        activePreset_ = name;
        saveConfig();
        emitState();
        result = getStatus();
        return true;
    }

    if (method == "clavis.deleteProfile") {
        std::string name = params.value("name", std::string());
        customProfiles_.erase(name);
        if (activePreset_ == name) activePreset_ = "custom";
        saveConfig();
        emitState();
        result = getStatus();
        return true;
    }

    errCode = RPC_METHOD_NOT_FOUND;
    errMsg = "Unknown method: " + method;
    return true;
}

} // namespace rog
