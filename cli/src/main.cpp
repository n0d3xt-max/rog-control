#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <nlohmann/json.hpp>
#include <string>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <vector>

#include "../../common/ipc_protocol.h"

using json = nlohmann::json;

namespace {

bool rpcCall(const std::string &method, const json &params, json &outResult, std::string &errOut) {
    std::string sockPath = rog::defaultSocketPath();
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) {
        errOut = "socket() failed";
        return false;
    }

    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (sockPath.size() >= sizeof(addr.sun_path)) {
        close(fd);
        errOut = "Socket path too long";
        return false;
    }
    std::strncpy(addr.sun_path, sockPath.c_str(), sizeof(addr.sun_path) - 1);

    if (connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0) {
        close(fd);
        errOut = "Cannot connect to rogd at " + sockPath + " (is rogd running?)";
        return false;
    }

    json req = {
        {"jsonrpc", "2.0"},
        {"id", 1},
        {"method", method},
        {"params", params}
    };
    std::string wire = req.dump() + "\n";
    if (send(fd, wire.data(), wire.size(), 0) != static_cast<ssize_t>(wire.size())) {
        close(fd);
        errOut = "Failed to send RPC request";
        return false;
    }

    std::string rx;
    char buf[4096];
    while (rx.find('\n') == std::string::npos) {
        ssize_t n = recv(fd, buf, sizeof(buf), 0);
        if (n <= 0) break;
        rx.append(buf, static_cast<size_t>(n));
    }
    close(fd);

    auto nl = rx.find('\n');
    if (nl == std::string::npos) {
        errOut = "Incomplete response from rogd";
        return false;
    }

    try {
        json resp = json::parse(rx.substr(0, nl));
        if (resp.contains("error") && !resp["error"].is_null()) {
            errOut = resp["error"].value("message", "RPC error");
            return false;
        }
        outResult = resp.value("result", json::object());
        return true;
    } catch (const std::exception &e) {
        errOut = std::string("Invalid JSON response: ") + e.what();
        return false;
    }
}

void printUsage() {
    std::cout
        << "rogctl — ASUS ROG Control Suite CLI (v" << rog::ROG_CONTROL_VERSION << ")\n\n"
        << "Usage: rogctl [--json] <command> [args...]\n\n"
        << "Commands:\n"
        << "  status                                Show all connected devices & status\n"
        << "  aura status                           Show cross-device Aura Sync state\n"
        << "  aura sync <on|off>                    Enable/disable cross-device Aura Sync\n"
        << "  aura set <mode> [#RRGGBB] [bright]    Set unified Aura lighting\n"
        << "  clavis status                         Show ROG Clavis DAC & DSP telemetry\n"
        << "  clavis bitdepth <16|24|32>            Switch USB Altset bit depth live\n"
        << "  clavis rate <44100..384000>           Lock PipeWire & Savitech sample rate\n"
        << "  clavis format <bits> <rate>           Set bit depth and sample rate together\n"
        << "  clavis preset <name>                  Apply flat|music|gaming|fps|movie|bass|vocal|<custom>\n"
        << "  clavis save-profile <name>            Save current DSP settings as custom profile\n"
        << "  clavis delete-profile <name>          Delete custom profile\n"
        << "  clavis eq <on|off|reset>              Toggle or reset 10-band EQ\n"
        << "  clavis eq band <0..9> <-12..+12>      Set individual EQ band gain (dB)\n"
        << "  clavis bypass <on|off|toggle>         Toggle Bit-Perfect / MQA Direct bypass\n"
        << "  clavis limiter <on|off>               Toggle Savitech DRC + EQ anti-clipping limiter\n"
        << "  clavis preamp <-18..+6>               Set DSP input preamp headroom (dB)\n"
        << "  clavis surround <on|off>              Toggle Virtual 7.1 HRIR spatializer\n"
        << "  clavis bass <on|off|0..100>           Toggle or set Bass Enhancement %\n"
        << "  clavis reverb <on|off|0..4>           Toggle or set Room Reverb (0..4)\n"
        << "  clavis voice <0..100>                 Set Voice Clarity %\n"
        << "  clavis mic mute|unmute                Toggle ALSA mic capture mute\n"
        << "  clavis mic volume <0..100>            Set ALSA mic capture volume %\n"
        << "  clavis mic anc <off|low|medium|high>  Set AI Noise-Canceling Mic level\n"
        << "  clavis rgb <mode> [#RRGGBB] [bright]  Set Clavis Aura RGB LED\n"
        << "  clavis default-output                 Route audio streams to Savitech 3DAR\n"
        << "  chakram status                        Show ROG Chakram X telemetry & settings\n"
        << "  chakram profile <1..5>                Switch active onboard profile\n"
        << "  chakram dpi <1..4> <dpi> [dpiY]       Set DPI stage (100..36000 in 50 steps)\n"
        << "  chakram polling <125..8000>           Set polling rate (>1000 Hz wired only)\n"
        << "  chakram debounce <4..32>              Set button response debounce (ms)\n"
        << "  chakram angle-snap <on|off>           Toggle angle snapping\n"
        << "  chakram angle-tune <-30..+30>         Set sensor angle tuning (degrees)\n"
        << "  chakram joystick <analog|digital>     Switch joystick mode\n"
        << "  chakram lod <low|high>                Set lift-off distance\n"
        << "  chakram power <sleepMin> [lowBat%]    Set idle sleep & low-battery alert\n"
        << "  chakram rgb <all|logo|scroll|underglow> <mode> [#RRGGBB] [bright]\n"
        << "  laptop status                         Show Zephyrus G14 telemetry & settings\n"
        << "  laptop profile <silent|balanced|turbo>\n"
        << "  laptop charge-limit <60|80|100>       Set battery charge limit\n"
        << "  laptop gpu <integrated|hybrid>\n"
        << "  laptop backlight <off|low|med|high>   Set white keyboard backlight level\n"
        << "  laptop fan-curve <cpu|gpu> <on|off> [data]\n"
        << "  laptop fan-curve reset                Reset fan curves to default\n"
        << "  laptop fan-preset <quiet|balanced|aggressive|<custom>>\n"
        << "  laptop calibrate-fans                 Measure 0% min and 100% max fan RPM\n";
}

void printChakramHuman(const json &m) {
    std::cout << "ASUS ROG Chakram X: " << (m.value("connected", false) ? "CONNECTED" : "DISCONNECTED");
    if (!m.value("connected", false)) { std::cout << "\n"; return; }
    std::cout << "  (" << m.value("transport", "") << ", max " << m.value("maxPollingHz", 1000) << " Hz)\n";
    std::cout << "  Battery:  " << m.value("batteryPct", 0) << "%"
              << (m.value("charging", false) ? " (Charging)" : "")
              << "  |  Sleep: " << m.value("sleepMin", 5) << "m  |  Low Alert: " << m.value("lowBatteryPct", 20) << "%\n";
    std::cout << "  Profile:  " << m.value("activeProfile", 1) << "/5  |  Active DPI Stage: "
              << m.value("activeDpiStage", 1) << "/4\n";
    if (m.contains("dpiX") && m["dpiX"].is_array()) {
        std::cout << "  DPI:      ";
        for (size_t i = 0; i < m["dpiX"].size(); ++i) {
            std::cout << (i ? " / " : "") << m["dpiX"][i].get<int>();
        }
        std::cout << "\n";
    }
    std::cout << "  Sensor:   " << m.value("pollingHz", 1000) << " Hz  |  Debounce "
              << m.value("debounceMs", 12) << " ms  |  LOD=" << m.value("lod", "low")
              << "  |  Snap=" << (m.value("angleSnap", false) ? "ON" : "OFF")
              << "  |  Tune=" << m.value("angleTune", 0) << "deg\n";
}

void printLaptopHuman(const json &l) {
    std::cout << l.value("model", "ASUS ROG Zephyrus G14") << ": "
              << (l.value("connected", false) ? "AVAILABLE" : "UNAVAILABLE") << "\n";
    if (!l.value("connected", false)) return;
    std::cout << "  Profile:  " << l.value("profile", "") << "  |  GPU: " << l.value("gpuMode", "")
              << "  |  Charge Limit: " << l.value("chargeLimit", 80) << "%\n";
    std::cout << "  Sensors:  CPU " << l.value("cpuTempC", 0.0) << "C (" << l.value("cpuFanRpm", 0) << " RPM)"
              << "  |  GPU " << l.value("gpuTempC", 0.0) << "C (" << l.value("gpuFanRpm", 0) << " RPM)"
              << "  |  " << l.value("powerW", 0.0) << " W"
              << "  |  Bat " << l.value("batteryPct", 0) << "% (" << l.value("batteryStatus", "") << ")\n";
}

void printClavisHuman(const json &c) {
    std::cout << "ASUS ROG Clavis: " << (c.value("connected", false) ? "CONNECTED" : "DISCONNECTED") << "\n";
    if (!c.value("connected", false)) return;
    std::cout << "  Bridge:   " << (c.value("bridgeRunning", false) ? "Running" : "Stopped")
              << "  (" << c.value("bitDepth", 32) << "-bit / " << c.value("sampleRate", 48000) << " Hz)\n";
    if (c.contains("telemetry")) {
        std::cout << "  Hardware: " << c["telemetry"].value("text", "") << "\n";
    }
    std::cout << "  Mode:     " << (c.value("bypass", false) ? "Bit-Perfect / MQA Direct" : "Savitech 3DAR DSP")
              << "  |  Preset: " << c.value("preset", "") << "\n";
    std::cout << "  DSP:      EQ=" << (c.value("eqEnabled", false) ? "ON" : "OFF")
              << "  7.1=" << (c.value("surround", false) ? "ON" : "OFF")
              << "  Bass=" << (c.value("bassEnabled", false) ? std::to_string(c.value("bassAmount", 0)) + "%" : "OFF")
              << "  Reverb=" << (c.value("reverbEnabled", false) ? std::to_string(c.value("reverbRoom", 0)) : "OFF")
              << "  Voice=" << c.value("voiceClarity", 0) << "%\n";
    std::cout << "  Protect:  Limiter=" << (c.value("limiter", true) ? "ON" : "OFF")
              << "  Preamp=" << c.value("preampDb", 0.0) << " dB\n";
    std::cout << "  Mic:      " << (c.value("micMuted", false) ? "MUTED" : "LIVE")
              << "  Vol=" << c.value("micVolume", 0) << "%"
              << "  ANC=" << c.value("micAncLevel", "off")
              << "  (RNNoise: " << (c.value("rnnoiseAvailable", false) ? "ready" : "install noise-suppression-for-voice") << ")\n";
    if (c.contains("rgb")) {
        std::cout << "  Aura RGB: " << c["rgb"].value("mode", "static")
                  << "  " << c["rgb"].value("color", "#FF0040")
                  << "  " << c["rgb"].value("brightness", 100) << "%\n";
    }
}

} // namespace

int main(int argc, char **argv) {
    bool jsonOut = false;
    std::vector<std::string> args;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--json") == 0 || std::strcmp(argv[i], "-j") == 0) {
            jsonOut = true;
        } else if (std::strcmp(argv[i], "--help") == 0 || std::strcmp(argv[i], "-h") == 0) {
            printUsage();
            return 0;
        } else {
            args.emplace_back(argv[i]);
        }
    }

    if (args.empty()) {
        printUsage();
        return 0;
    }

    std::string method;
    json params = json::object();

    const std::string &cmd = args[0];
    if (cmd == "status") {
        method = "daemon.status";
    } else if (cmd == "ping") {
        method = "daemon.ping";
    } else if (cmd == "aura") {
        if (args.size() < 2 || args[1] == "status") {
            method = "aura.get";
        } else if (args[1] == "sync" && args.size() >= 3) {
            method = "aura.set";
            params["synced"] = (args[2] == "on" || args[2] == "1" || args[2] == "true");
        } else if (args[1] == "set" && args.size() >= 3) {
            method = "aura.set";
            params["mode"] = args[2];
            if (args.size() >= 4) params["color"] = args[3];
            if (args.size() >= 5) params["brightness"] = std::atoi(args[4].c_str());
            if (args.size() >= 6) params["speed"] = std::atoi(args[5].c_str());
        } else {
            std::cerr << "Invalid aura command\n";
            return 1;
        }
    } else if (cmd == "clavis") {
        if (args.size() < 2 || args[1] == "status") {
            method = "clavis.get";
        } else if (args[1] == "bitdepth" && args.size() >= 3) {
            method = "clavis.setFormat";
            params["bitDepth"] = std::atoi(args[2].c_str());
        } else if (args[1] == "rate" && args.size() >= 3) {
            method = "clavis.setFormat";
            params["sampleRate"] = std::atoi(args[2].c_str());
        } else if (args[1] == "format" && args.size() >= 4) {
            method = "clavis.setFormat";
            params["bitDepth"] = std::atoi(args[2].c_str());
            params["sampleRate"] = std::atoi(args[3].c_str());
        } else if (args[1] == "preset" && args.size() >= 3) {
            method = "clavis.setPreset";
            params["name"] = args[2];
        } else if (args[1] == "save-profile" && args.size() >= 3) {
            method = "clavis.saveProfile";
            params["name"] = args[2];
        } else if (args[1] == "delete-profile" && args.size() >= 3) {
            method = "clavis.deleteProfile";
            params["name"] = args[2];
        } else if (args[1] == "bypass") {
            method = "clavis.setBypass";
            if (args.size() >= 3 && args[2] != "toggle") {
                params["enabled"] = (args[2] == "on" || args[2] == "1" || args[2] == "true");
            }
        } else if (args[1] == "eq" && args.size() >= 3) {
            method = "clavis.setEq";
            if (args[2] == "on" || args[2] == "off") {
                params["enabled"] = (args[2] == "on");
            } else if (args[2] == "reset") {
                params["gains"] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
            } else if (args[2] == "band" && args.size() >= 5) {
                params["band"] = std::atoi(args[3].c_str());
                params["gainDb"] = std::atof(args[4].c_str());
            } else {
                std::cerr << "Usage: rogctl clavis eq <on|off|reset|band <0..9> <db>>\n";
                return 1;
            }
        } else if (args[1] == "limiter" && args.size() >= 3) {
            method = "clavis.setDsp";
            params["limiter"] = (args[2] == "on" || args[2] == "1" || args[2] == "true");
        } else if (args[1] == "preamp" && args.size() >= 3) {
            method = "clavis.setDsp";
            params["preampDb"] = std::atof(args[2].c_str());
        } else if (args[1] == "surround" && args.size() >= 3) {
            method = "clavis.setDsp";
            params["surround"] = (args[2] == "on" || args[2] == "1" || args[2] == "true");
        } else if (args[1] == "bass" && args.size() >= 3) {
            method = "clavis.setDsp";
            if (args[2] == "on" || args[2] == "off") params["bassEnabled"] = (args[2] == "on");
            else params["bassAmount"] = std::atoi(args[2].c_str());
        } else if (args[1] == "reverb" && args.size() >= 3) {
            method = "clavis.setDsp";
            if (args[2] == "on" || args[2] == "off") params["reverbEnabled"] = (args[2] == "on");
            else params["reverbRoom"] = std::atoi(args[2].c_str());
        } else if (args[1] == "voice" && args.size() >= 3) {
            method = "clavis.setDsp";
            params["voiceClarity"] = std::atoi(args[2].c_str());
        } else if (args[1] == "mic" && args.size() >= 3) {
            method = "clavis.setMic";
            if (args[2] == "mute") params["muted"] = true;
            else if (args[2] == "unmute") params["muted"] = false;
            else if (args[2] == "volume" && args.size() >= 4) params["volume"] = std::atoi(args[3].c_str());
            else if (args[2] == "anc" && args.size() >= 4) params["anc"] = args[3];
            else {
                std::cerr << "Usage: rogctl clavis mic <mute|unmute|volume <0..100>|anc <off|low|medium|high>>\n";
                return 1;
            }
        } else if (args[1] == "rgb" && args.size() >= 3) {
            method = "clavis.setRgb";
            params["mode"] = args[2];
            if (args.size() >= 4) params["color"] = args[3];
            if (args.size() >= 5) params["brightness"] = std::atoi(args[4].c_str());
        } else if (args[1] == "default-output") {
            method = "clavis.setDefaultOutput";
        } else {
            std::cerr << "Unknown clavis command: " << args[1] << "\n";
            return 1;
        }
    } else if (cmd == "chakram") {
        if (args.size() < 2 || args[1] == "status") {
            method = "chakram.get";
        } else if (args[1] == "profile" && args.size() >= 3) {
            method = "chakram.setProfile";
            params["active"] = std::atoi(args[2].c_str());
        } else if (args[1] == "dpi" && args.size() >= 4) {
            method = "chakram.setPerformance";
            params["stage"] = std::atoi(args[2].c_str());
            params["dpi"] = std::atoi(args[3].c_str());
            if (args.size() >= 5) {
                params["independentXY"] = true;
                params["dpiY"] = std::atoi(args[4].c_str());
            }
        } else if (args[1] == "polling" && args.size() >= 3) {
            method = "chakram.setPerformance";
            params["pollingHz"] = std::atoi(args[2].c_str());
        } else if (args[1] == "debounce" && args.size() >= 3) {
            method = "chakram.setPerformance";
            params["debounceMs"] = std::atoi(args[2].c_str());
        } else if (args[1] == "angle-snap" && args.size() >= 3) {
            method = "chakram.setPerformance";
            params["angleSnap"] = (args[2] == "on" || args[2] == "1" || args[2] == "true");
        } else if (args[1] == "angle-tune" && args.size() >= 3) {
            method = "chakram.setPerformance";
            params["angleTune"] = std::atoi(args[2].c_str());
        } else if (args[1] == "joystick" && args.size() >= 3) {
            method = "chakram.setJoystick";
            params["mode"] = args[2];
        } else if (args[1] == "lod" && args.size() >= 3) {
            method = "chakram.setSurface";
            params["lod"] = args[2];
        } else if (args[1] == "power" && args.size() >= 3) {
            method = "chakram.setPower";
            params["sleepMin"] = std::atoi(args[2].c_str());
            if (args.size() >= 4) params["lowBatteryPct"] = std::atoi(args[3].c_str());
        } else if (args[1] == "rgb" && args.size() >= 4) {
            method = "chakram.setRgb";
            params["zone"] = args[2];
            params["mode"] = args[3];
            if (args.size() >= 5) params["color"] = args[4];
            if (args.size() >= 6) params["brightness"] = std::atoi(args[5].c_str());
        } else {
            std::cerr << "Unknown chakram command: " << args[1] << "\n";
            return 1;
        }
    } else if (cmd == "laptop") {
        if (args.size() < 2 || args[1] == "status") {
            method = "laptop.get";
        } else if (args[1] == "profile" && args.size() >= 3) {
            method = "laptop.setProfile";
            params["profile"] = args[2];
        } else if (args[1] == "charge-limit" && args.size() >= 3) {
            method = "laptop.setChargeLimit";
            params["limit"] = std::atoi(args[2].c_str());
        } else if (args[1] == "gpu" && args.size() >= 3) {
            method = "laptop.setGpuMode";
            params["mode"] = args[2];
        } else if (args[1] == "backlight" && args.size() >= 3) {
            method = "laptop.setBacklight";
            params["level"] = args[2];
        } else if (args[1] == "fan-curve" && args.size() >= 3) {
            method = "laptop.setFanCurve";
            if (args[2] == "reset") {
                params["reset"] = true;
            } else if (args.size() >= 4) {
                params["fan"] = args[2];
                params["enabled"] = (args[3] == "on" || args[3] == "true" || args[3] == "1");
                if (args.size() >= 5) params["data"] = args[4];
            } else {
                std::cerr << "Usage: rogctl laptop fan-curve <cpu|gpu> <on|off> [data] | reset\n";
                return 1;
            }
        } else if (args[1] == "fan-preset" && args.size() >= 3) {
            method = "laptop.applyFanPreset";
            params["name"] = args[2];
            if (args.size() >= 4) params["fan"] = args[3];
        } else if (args[1] == "calibrate-fans") {
            method = "laptop.calibrateFans";
        } else {
            std::cerr << "Unknown laptop command: " << args[1] << "\n";
            return 1;
        }
    } else {
        std::cerr << "Unknown command: " << cmd << "\n";
        return 1;
    }

    json res;
    std::string err;
    if (!rpcCall(method, params, res, err)) {
        if (jsonOut) {
            std::cout << json({{"error", err}}).dump() << "\n";
        } else {
            std::cerr << "Error: " << err << "\n";
        }
        return 1;
    }

    if (jsonOut) {
        std::cout << res.dump(2) << "\n";
    } else if (method == "daemon.status") {
        std::cout << "rogd v" << res.value("version", "") << "  (uptime " << res.value("uptimeSec", 0) << "s)\n";
        if (res.contains("aura")) {
            const auto &a = res["aura"];
            std::cout << "Aura Sync: " << (a.value("synced", false) ? "SYNCED" : "INDEPENDENT")
                      << "  (" << a.value("mode", "") << " " << a.value("color", "")
                      << " " << a.value("brightness", 100) << "%)\n";
        }
        if (res.contains("modules") && res["modules"].contains("clavis")) {
            printClavisHuman(res["modules"]["clavis"]);
        }
        if (res.contains("modules") && res["modules"].contains("chakram")) {
            printChakramHuman(res["modules"]["chakram"]);
        }
        if (res.contains("modules") && res["modules"].contains("laptop")) {
            printLaptopHuman(res["modules"]["laptop"]);
        }
    } else if (method.rfind("clavis.", 0) == 0 && method != "clavis.setDefaultOutput") {
        printClavisHuman(res);
    } else if (method.rfind("chakram.", 0) == 0) {
        printChakramHuman(res);
    } else if (method.rfind("laptop.", 0) == 0) {
        printLaptopHuman(res);
    } else {
        std::cout << res.dump(2) << "\n";
    }
    return 0;
}
