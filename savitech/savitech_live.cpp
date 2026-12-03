#include <arpa/inet.h>
#include <limits.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <pulse/error.h>
#include <pulse/simple.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

static bool file_exists(const std::string &p) {
    struct stat st{};
    return stat(p.c_str(), &st) == 0;
}

static std::string get_self_dir() {
    char buf[PATH_MAX]{};
    ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n <= 0) return ".";
    buf[n] = '\0';
    std::string s(buf);
    auto slash = s.rfind('/');
    return (slash != std::string::npos) ? s.substr(0, slash) : ".";
}

static std::string resolve_savitech_dir() {
    if (const char *env = getenv("ROG_SAVITECH_DIR"); env && *env) {
        if (file_exists(std::string(env) + "/savitech_worker.exe.so")) return env;
    }
    std::string selfDir = get_self_dir();
    const std::vector<std::string> candidates = {
        selfDir,
        "/usr/lib/rog-control/savitech",
        "/usr/local/lib/rog-control/savitech"
    };
    for (const auto &d : candidates) {
        if (file_exists(d + "/savitech_worker.exe.so")) return d;
    }
    return selfDir;
}

static std::string resolve_asset(const std::string &filename) {
    const char *home = getenv("HOME");
    std::vector<std::string> candidates;
    if (const char *env = getenv("ROG_SAVITECH_DATA_DIR"); env && *env) {
        candidates.push_back(std::string(env) + "/" + filename);
    }
    if (home && *home) {
        candidates.push_back(std::string(home) + "/.local/share/rog-control/savitech/" + filename);
    }
    candidates.push_back("/usr/share/rog-control/savitech/" + filename);
    for (const auto &p : candidates) {
        if (file_exists(p)) return p;
    }
    return candidates.empty() ? filename : candidates.front();
}

static std::string linux_to_wine_path(const std::string &p) {
    std::string out = "Z:";
    for (char c : p) out.push_back(c == '/' ? '\\' : c);
    return out;
}

#pragma pack(push, 1)
struct MsgHeader {
    uint32_t type;   // 1 = AUDIO, 2 = SET_BLOB, 3 = QUIT, 4 = SET_PROP
    uint32_t length;
};
struct PropMsg {
    uint32_t pid;
    uint32_t value;
};
#pragma pack(pop)

// Savitech 0x5C4 (1476-byte) AudioSetting offsets (verified via Ghidra)
static constexpr size_t BLOB_SIZE         = 0x5C4;
static constexpr size_t OFF_HRIR_ENABLE   = 0x120; // int32_t[8]
static constexpr size_t OFF_REVERB_ROOM   = 0x180; // int32_t
static constexpr size_t OFF_BASS_ACTIVE   = 0x19C; // uint8_t
static constexpr size_t OFF_BASS_AMOUNT   = 0x1AB; // float (0.0..10.0)
static constexpr size_t OFF_EFFECT_OPT    = 0x1E3; // uint8_t bitmask
static constexpr size_t OFF_EQ_GAINS      = 0x274; // float[10]
static constexpr size_t OFF_VOICE_CLARITY = 0x4F8; // float (0.0..10.0)
static constexpr size_t OFF_DRC_LIMITER   = 0x500; // uint32_t (0/1)

// Savitech {F60DAAE5-D80F-409A-BA31-A754DFABE37F} scalar property PIDs (verified via Ghidra)
static constexpr uint32_t PID_EQ_COMP_GAIN = 0x23; // 35: EqualizerCompensationGainEnable
static constexpr uint32_t PID_EQ_LIMITER   = 0x2A; // 42: EqualizerLimiterEnable

// Effect bitmask flags in ar_process_effect_option (0x1E3) — experimentally verified!
static constexpr uint8_t BASE_MASK     = 0x2A; // Required base pipeline (never clear!)
static constexpr uint8_t BIT_EQ        = 0x01; // 10-Band Parametric EQ
static constexpr uint8_t BIT_BASS      = 0x10; // Bass Enhancement
static constexpr uint8_t BIT_SURROUND  = 0x40; // Virtual 7.1 HRIR Spatializer
static constexpr uint8_t BIT_REVERB    = 0x80; // Room Reverb
static constexpr uint8_t MASK_SURROUND = BIT_SURROUND;

static const int EQ_FREQS[10] = {32, 64, 125, 250, 500, 1000, 2000, 4000, 8000, 16000};

static std::atomic<bool> g_running{true};
static std::atomic<bool> g_bypass{false};
static std::atomic<float> g_preampLinear{1.0f}; // 0.0 dB default (Savitech DRC + EQ Limiter active)
static std::atomic<float> g_preampDb{0.0f};
static std::atomic<bool> g_limiterOn{true};
static uint32_t g_sampleRate = 48000;
static uint32_t g_bitDepth = 32;
static std::mutex g_sockMtx;
static int g_clientFd = -1;
static std::vector<uint8_t> g_blob;
static int g_nullSinkModuleId = -1;

static void on_sigint(int) {
    g_running = false;
}

static bool recv_all(int fd, void *buf, size_t n) {
    char *p = (char*)buf;
    while (n > 0) {
        ssize_t r = recv(fd, p, n, 0);
        if (r <= 0) return false;
        p += r;
        n -= (size_t)r;
    }
    return true;
}

static bool send_all(int fd, const void *buf, size_t n) {
    const char *p = (const char*)buf;
    while (n > 0) {
        ssize_t r = send(fd, p, n, MSG_NOSIGNAL);
        if (r <= 0) return false;
        p += r;
        n -= (size_t)r;
    }
    return true;
}

static uint32_t push_blob_to_worker() {
    std::lock_guard<std::mutex> lk(g_sockMtx);
    if (g_clientFd < 0) return 0xFFFFFFFF;
    MsgHeader hdr{2, (uint32_t)g_blob.size()};
    if (!send_all(g_clientFd, &hdr, sizeof(hdr))) return 0xFFFFFFFF;
    if (!send_all(g_clientFd, g_blob.data(), g_blob.size())) return 0xFFFFFFFF;
    uint32_t res = 0xFFFFFFFF;
    if (!recv_all(g_clientFd, &res, sizeof(res))) return 0xFFFFFFFF;
    return res;
}

static uint32_t push_prop_to_worker(uint32_t pid, uint32_t val) {
    std::lock_guard<std::mutex> lk(g_sockMtx);
    if (g_clientFd < 0) return 0xFFFFFFFF;
    MsgHeader hdr{4, sizeof(PropMsg)};
    PropMsg pm{pid, val};
    if (!send_all(g_clientFd, &hdr, sizeof(hdr))) return 0xFFFFFFFF;
    if (!send_all(g_clientFd, &pm, sizeof(pm))) return 0xFFFFFFFF;
    uint32_t res = 0xFFFFFFFF;
    if (!recv_all(g_clientFd, &res, sizeof(res))) return 0xFFFFFFFF;
    return res;
}

static void apply_limiter_state(bool on) {
    g_limiterOn = on;
    uint32_t drc = on ? 1u : 0u;
    memcpy(&g_blob[OFF_DRC_LIMITER], &drc, sizeof(drc));
    push_blob_to_worker();
    push_prop_to_worker(PID_EQ_LIMITER, drc);
    push_prop_to_worker(PID_EQ_COMP_GAIN, drc);
}

static void print_status() {
    uint8_t opt = g_blob[OFF_EFFECT_OPT];
    uint8_t bassOn = g_blob[OFF_BASS_ACTIVE];
    float bassAmt = 0.0f;
    memcpy(&bassAmt, &g_blob[OFF_BASS_AMOUNT], sizeof(float));
    int32_t revRoom = 0;
    memcpy(&revRoom, &g_blob[OFF_REVERB_ROOM], sizeof(int32_t));
    float voiceAmt = 0.0f;
    memcpy(&voiceAmt, &g_blob[OFF_VOICE_CLARITY], sizeof(float));
    uint32_t drcOn = 0;
    memcpy(&drcOn, &g_blob[OFF_DRC_LIMITER], sizeof(uint32_t));
    float eq[10];
    memcpy(eq, &g_blob[OFF_EQ_GAINS], sizeof(eq));

    printf("\n--- Savitech 3DAR Live Status ---\n");
    printf("  Format:      %u-bit / %u Hz\n", g_bitDepth, g_sampleRate);
    printf("  Bypass:      %s\n", g_bypass ? "ON (BIT-PERFECT PASSTHROUGH)" : "OFF (3DAR ACTIVE)");
    printf("  Limiter/DRC: %s | Voice Clarity: %.1f | Pre-Amp: %+.1f dB\n",
           drcOn ? "ON" : "OFF", voiceAmt, g_preampDb.load());
    printf("  Effect Mask: 0x%02X [EQ:%d Surround7.1:%d Reverb:%d(room=%d) Bass:%d(active=%d, amt=%.1f)]\n",
           opt, (opt & BIT_EQ) ? 1 : 0, (opt & MASK_SURROUND) == MASK_SURROUND ? 1 : 0,
           (opt & BIT_REVERB) ? 1 : 0, revRoom, (opt & BIT_BASS) ? 1 : 0, bassOn, bassAmt);
    printf("  10-Band EQ:  ");
    for (int i = 0; i < 10; i++) {
        printf("%dHz:%+.1f ", EQ_FREQS[i], eq[i]);
    }
    printf("\n---------------------------------\n");
}

static void apply_preset(const std::string &name) {
    float eq[10] = {0};
    uint8_t opt = 0;
    uint8_t bassAct = 0;
    float bassAmt = 0.0f;
    int32_t revRoom = 0;
    int32_t hrir[8] = {1, 1, 1, 1, 1, 0, 1, 1};

    if (name == "flat") {
        opt = BASE_MASK | BIT_EQ;
    } else if (name == "music") {
        float m[10] = {3.0f, 2.5f, 1.0f, 0.0f, -0.5f, 0.5f, 1.5f, 2.5f, 3.5f, 3.0f};
        memcpy(eq, m, sizeof(eq));
        opt = BASE_MASK | BIT_EQ | BIT_BASS;
        bassAct = 1; bassAmt = 3.5f;
    } else if (name == "gaming") {
        float m[10] = {4.0f, 3.0f, 1.5f, 0.0f, 1.0f, 2.0f, 3.0f, 3.5f, 2.5f, 1.5f};
        memcpy(eq, m, sizeof(eq));
        opt = BASE_MASK | BIT_EQ | MASK_SURROUND | BIT_BASS;
        bassAct = 1; bassAmt = 5.0f;
    } else if (name == "fps") {
        float m[10] = {-2.0f, -1.0f, 0.0f, 1.0f, 2.5f, 4.0f, 5.0f, 5.5f, 4.0f, 2.0f};
        memcpy(eq, m, sizeof(eq));
        opt = BASE_MASK | BIT_EQ | MASK_SURROUND;
        bassAct = 0; bassAmt = 0.0f;
    } else if (name == "movie") {
        float m[10] = {4.5f, 3.5f, 2.0f, 0.0f, 1.0f, 1.5f, 1.5f, 2.0f, 3.0f, 2.5f};
        memcpy(eq, m, sizeof(eq));
        opt = BASE_MASK | BIT_EQ | MASK_SURROUND | BIT_REVERB | BIT_BASS;
        bassAct = 1; bassAmt = 6.0f; revRoom = 2;
    } else if (name == "bass") {
        float m[10] = {6.5f, 5.5f, 3.5f, 1.0f, 0.0f, 0.0f, 0.5f, 1.5f, 2.0f, 1.5f};
        memcpy(eq, m, sizeof(eq));
        opt = BASE_MASK | BIT_EQ | BIT_BASS;
        bassAct = 1; bassAmt = 8.0f;
    } else if (name == "vocal") {
        float m[10] = {-2.0f, -1.0f, 0.0f, 2.0f, 4.0f, 5.0f, 3.5f, 2.0f, 1.0f, 0.0f};
        memcpy(eq, m, sizeof(eq));
        opt = BASE_MASK | BIT_EQ;
    } else {
        printf("Unknown preset '%s'. Available: flat, music, gaming, fps, movie, bass, vocal\n", name.c_str());
        return;
    }

    uint32_t drc = g_limiterOn ? 1u : 0u;
    memcpy(&g_blob[OFF_HRIR_ENABLE], hrir, sizeof(hrir));
    memcpy(&g_blob[OFF_REVERB_ROOM], &revRoom, sizeof(revRoom));
    g_blob[OFF_BASS_ACTIVE] = bassAct;
    memcpy(&g_blob[OFF_BASS_AMOUNT], &bassAmt, sizeof(bassAmt));
    g_blob[OFF_EFFECT_OPT] = opt;
    memcpy(&g_blob[OFF_EQ_GAINS], eq, sizeof(eq));
    memcpy(&g_blob[OFF_DRC_LIMITER], &drc, sizeof(drc));

    uint32_t hr = push_blob_to_worker();
    printf("Applied preset '%s' (hr=0x%08X)\n", name.c_str(), hr);
    print_status();
}

static void print_help() {
    printf("\nCommands:\n");
    printf("  preset <flat|music|gaming|fps|movie|bass|vocal>\n");
    printf("  bypass                 - toggle dry passthrough vs Savitech 3DAR\n");
    printf("  surround <on|off>      - toggle Virtual 7.1 HRIR Spatializer\n");
    printf("  eq <on|off>            - toggle 10-band EQ\n");
    printf("  eq <0..9> <dB>         - set band gain (-12..+12 dB; 0=32Hz .. 9=16kHz)\n");
    printf("  bass <on|off|0..100>   - toggle or set Bass Enhancement amount\n");
    printf("  reverb <on|off|0..4>   - toggle or set Reverb room type\n");
    printf("  mask <hex>             - set raw ar_process_effect_option byte (e.g. mask ff)\n");
    printf("  status                 - show current DSP state\n");
    printf("  quit                   - exit and remove virtual sink\n\n");
}

static int run_cmd_capture_int(const std::string &cmd) {
    FILE *p = popen(cmd.c_str(), "r");
    if (!p) return -1;
    int val = -1;
    if (fscanf(p, "%d", &val) != 1) val = -1;
    pclose(p);
    return val;
}

static void cleanup_null_sink() {
    if (g_nullSinkModuleId >= 0) {
        char cmd[128];
        snprintf(cmd, sizeof(cmd), "pactl unload-module %d >/dev/null 2>&1", g_nullSinkModuleId);
        (void)system(cmd);
        g_nullSinkModuleId = -1;
    }
}

static void configure_pipewire_hardware(const std::string &targetSink, uint32_t rate, uint32_t bits) {
    // 1. Force PipeWire graph clock rate to exact hardware rate (0 resampling)
    {
        char cmd[256];
        snprintf(cmd, sizeof(cmd), "pw-metadata -n settings 0 clock.force-rate %u >/dev/null 2>&1", rate);
        (void)system(cmd);
    }
    // 2. Switch target ALSA PipeWire node bit depth (Altset 1=S16LE, 2=S24_3LE, 3=S32LE)
    if (!targetSink.empty()) {
        std::string findCmd =
            "pw-cli list-objects Node 2>/dev/null | awk '/id [0-9]+/{id=$2; gsub(\",\",\"\",id)} /" +
            targetSink + "/{print id; exit}'";
        int nodeId = run_cmd_capture_int(findCmd);
        if (nodeId > 0) {
            const char *fmtStr = (bits == 16) ? "S16LE" : (bits == 24 ? "S24LE" : "S32LE");
            const char *ditherStr = (bits == 16) ? "triangular" : "none";
            char cmd[512];
            snprintf(cmd, sizeof(cmd),
                     "pw-cli s %d Props '{ params = [ \"audio.format\" \"%s\" \"dither.method\" \"%s\" ] }' >/dev/null 2>&1",
                     nodeId, fmtStr, ditherStr);
            (void)system(cmd);
            // Briefly suspend/resume sink so PipeWire reopens ALSA hw_params at the new Altset
            // even when session.suspend-timeout-seconds = 0 and sample rate is unchanged.
            std::string suspCmd =
                "pactl suspend-sink '" + targetSink + "' 1 >/dev/null 2>&1 && "
                "sleep 0.05 && "
                "pactl suspend-sink '" + targetSink + "' 0 >/dev/null 2>&1";
            (void)system(suspCmd.c_str());
            printf("Configured PipeWire node %d (%s) → %s @ %u Hz (dither=%s)\n",
                   nodeId, targetSink.c_str(), fmtStr, rate, ditherStr);
        }
    }
}

int main(int argc, char **argv) {
    signal(SIGINT, on_sigint);
    signal(SIGTERM, on_sigint);

    std::string targetSink = (argc > 1) ? argv[1] : "";
    if (argc > 2) {
        uint32_t r = (uint32_t)atoi(argv[2]);
        if (r == 44100 || r == 48000 || r == 88200 || r == 96000 ||
            r == 176400 || r == 192000 || r == 352800 || r == 384000) {
            g_sampleRate = r;
        }
    }
    if (argc > 3) {
        uint32_t b = (uint32_t)atoi(argv[3]);
        if (b == 16 || b == 24 || b == 32) {
            g_bitDepth = b;
        }
    }
    const uint32_t frames = g_sampleRate / 100; // exact 10 ms block (441..3840)

    // Configure PipeWire hardware rate + bit depth before creating streams
    configure_pipewire_hardware(targetSink, g_sampleRate, g_bitDepth);

    // 1. Load AsusDefault.3dar (user-supplied in ~/.local/share/rog-control/savitech/)
    std::string blobPath = resolve_asset("AsusDefault.3dar");
    FILE *fp = fopen(blobPath.c_str(), "rb");
    if (!fp) {
        fprintf(stderr, "Failed to open %s — place AsusDefault.3dar in ~/.local/share/rog-control/savitech/\n", blobPath.c_str());
        return 1;
    }
    g_blob.resize(BLOB_SIZE);
    if (fread(g_blob.data(), 1, BLOB_SIZE, fp) != BLOB_SIZE) {
        fprintf(stderr, "Short read on AsusDefault.3dar\n");
        fclose(fp);
        return 1;
    }
    fclose(fp);

    // 2. Bind ephemeral TCP server on 127.0.0.1
    int listenFd = socket(AF_INET, SOCK_STREAM, 0);
    int opt = 1;
    setsockopt(listenFd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    if (bind(listenFd, (sockaddr*)&addr, sizeof(addr)) != 0 || listen(listenFd, 1) != 0) {
        perror("bind/listen");
        return 1;
    }
    socklen_t alen = sizeof(addr);
    getsockname(listenFd, (sockaddr*)&addr, &alen);
    int port = ntohs(addr.sin_port);

    // 3. Fork & exec Wine Savitech APO worker at exact sample rate
    std::string savitechDir = resolve_savitech_dir();
    std::string workerPath = savitechDir + "/savitech_worker.exe.so";
    std::string apoDllLinux = resolve_asset("LhdcXAsusUsbApo.dll");
    std::string apoDllWine = linux_to_wine_path(apoDllLinux);

    pid_t workerPid = fork();
    if (workerPid == 0) {
        close(listenFd);
        setenv("WINEDLLPATH", savitechDir.c_str(), 1);
        setenv("WINEDEBUG", "-all", 1);
        std::string portStr = std::to_string(port);
        std::string rateStr = std::to_string(g_sampleRate);
        execlp("wine", "wine",
               workerPath.c_str(),
               portStr.c_str(),
               apoDllWine.c_str(),
               rateStr.c_str(),
               (char*)NULL);
        _exit(127);
    }

    printf("Starting Savitech 3DAR Winelib worker (port %d, %u-bit / %u Hz)...\n",
           port, g_bitDepth, g_sampleRate);
    g_clientFd = accept(listenFd, NULL, NULL);
    close(listenFd);
    if (g_clientFd < 0) {
        perror("accept");
        kill(workerPid, SIGTERM);
        return 1;
    }
    int flag = 1;
    setsockopt(g_clientFd, IPPROTO_TCP, TCP_NODELAY, &flag, sizeof(flag));

    // Enable Savitech internal DRC + EQ Limiter + EQ Compensation Gain, then apply initial Music preset
    apply_limiter_state(true);
    apply_preset("music");

    // 4. Create PipeWire/PulseAudio virtual sink "ROG Clavis (Savitech 3DAR)" at exact sample rate
    {
        char modCmd[512];
        snprintf(modCmd, sizeof(modCmd),
                 "pactl load-module module-null-sink "
                 "sink_name=savitech_3dar "
                 "sink_properties=device.description=ROG_Clavis_Savitech_3DAR "
                 "rate=%u channels=2 format=float32le",
                 g_sampleRate);
        g_nullSinkModuleId = run_cmd_capture_int(modCmd);
    }
    if (g_nullSinkModuleId < 0) {
        fprintf(stderr, "Failed to create PipeWire virtual sink via pactl!\n");
        kill(workerPid, SIGTERM);
        return 1;
    }
    printf("Created virtual sink 'ROG_Clavis_Savitech_3DAR' (module %d, %u-bit @ %u Hz).\n",
           g_nullSinkModuleId, g_bitDepth, g_sampleRate);
    printf(">>> Select 'ROG_Clavis_Savitech_3DAR' as your output device (or route Spotify to it)!\n");
    if (!targetSink.empty()) {
        printf(">>> Output routed to target sink: %s\n", targetSink.c_str());
    } else {
        printf(">>> Output routed to your current default sink (plug in ROG Clavis and set it as default, or pass sink name as arg 1).\n");
    }

    // 5. Open capture from savitech_3dar.monitor and playback to targetSink (or default)
    pa_sample_spec ss{};
    ss.format = PA_SAMPLE_FLOAT32LE;
    ss.rate = g_sampleRate;
    ss.channels = 2;

    pa_buffer_attr attr{};
    const uint32_t blockBytes = frames * 2 * sizeof(float); // exact 10 ms at g_sampleRate
    attr.maxlength = blockBytes * 8;
    attr.tlength   = blockBytes * 4;
    attr.prebuf    = blockBytes * 2;
    attr.minreq    = blockBytes;
    attr.fragsize  = blockBytes;

    int err = 0;
    pa_simple *cap = pa_simple_new(NULL, "Savitech 3DAR Bridge", PA_STREAM_RECORD,
                                   "savitech_3dar.monitor", "Savitech Input", &ss, NULL, &attr, &err);
    if (!cap) {
        fprintf(stderr, "pa_simple_new(record) failed: %s\n", pa_strerror(err));
        cleanup_null_sink();
        kill(workerPid, SIGTERM);
        return 1;
    }
    pa_simple *play = pa_simple_new(NULL, "Savitech 3DAR Bridge", PA_STREAM_PLAYBACK,
                                    targetSink.empty() ? NULL : targetSink.c_str(),
                                    "Savitech 3DAR Output", &ss, NULL, &attr, &err);
    if (!play) {
        fprintf(stderr, "pa_simple_new(playback) failed: %s\n", pa_strerror(err));
        pa_simple_free(cap);
        cleanup_null_sink();
        kill(workerPid, SIGTERM);
        return 1;
    }

    // 6. Start real-time audio pumping thread
    std::thread audioThread([&]() {
        std::vector<float> inBuf(frames * 2);
        std::vector<float> outBuf(frames * 2);
        int paErr = 0;
        while (g_running) {
            if (pa_simple_read(cap, inBuf.data(), blockBytes, &paErr) < 0) {
                if (g_running) fprintf(stderr, "pa_simple_read error: %s\n", pa_strerror(paErr));
                break;
            }
            if (g_bypass) {
                memcpy(outBuf.data(), inBuf.data(), blockBytes);
            } else {
                // Apply input headroom preamp before Savitech DSP so boosts never clip internally
                const float pre = g_preampLinear.load(std::memory_order_relaxed);
                for (size_t i = 0; i < inBuf.size(); ++i) {
                    inBuf[i] *= pre;
                }
                {
                    std::lock_guard<std::mutex> lk(g_sockMtx);
                    MsgHeader hdr{1, blockBytes};
                    if (!send_all(g_clientFd, &hdr, sizeof(hdr)) ||
                        !send_all(g_clientFd, inBuf.data(), blockBytes) ||
                        !recv_all(g_clientFd, outBuf.data(), blockBytes)) {
                        if (g_running) fprintf(stderr, "[bridge] Worker disconnected!\n");
                        g_running = false;
                        break;
                    }
                }
                // Soft-knee brickwall limiter at +/-0.98 so output never hard-clips or glitches
                for (size_t i = 0; i < outBuf.size(); ++i) {
                    float x = outBuf[i];
                    float ax = std::fabs(x);
                    if (ax > 0.90f) {
                        x = std::copysign(0.90f + 0.08f * std::tanh((ax - 0.90f) / 0.08f), x);
                        outBuf[i] = x;
                    }
                }
            }
            if (pa_simple_write(play, outBuf.data(), blockBytes, &paErr) < 0) {
                if (g_running) fprintf(stderr, "pa_simple_write error: %s\n", pa_strerror(paErr));
                break;
            }
        }
    });

    print_help();

    // 7. Interactive control loop
    std::string line;
    while (g_running) {
        printf("3dar> ");
        fflush(stdout);
        if (!std::getline(std::cin, line)) break;
        std::istringstream iss(line);
        std::string cmd;
        if (!(iss >> cmd)) continue;

        if (cmd == "quit" || cmd == "exit" || cmd == "q") {
            g_running = false;
            break;
        } else if (cmd == "help" || cmd == "?") {
            print_help();
        } else if (cmd == "status") {
            print_status();
        } else if (cmd == "bypass") {
            std::string arg1;
            if (iss >> arg1) {
                g_bypass = (arg1 == "on" || arg1 == "1" || arg1 == "true");
            } else {
                g_bypass = !g_bypass;
            }
            printf("Bypass: %s\n", g_bypass ? "ON (dry)" : "OFF (Savitech 3DAR active)");
        } else if (cmd == "preset") {
            std::string p;
            if (iss >> p) apply_preset(p);
            else printf("Usage: preset <flat|music|gaming|fps|movie|bass|vocal>\n");
        } else if (cmd == "surround") {
            std::string arg1;
            if (iss >> arg1) {
                if (arg1 == "on") g_blob[OFF_EFFECT_OPT] |= MASK_SURROUND;
                else g_blob[OFF_EFFECT_OPT] &= (uint8_t)~MASK_SURROUND;
                uint32_t hr = push_blob_to_worker();
                printf("Virtual 7.1 Surround %s (hr=0x%08X)\n", arg1.c_str(), hr);
                print_status();
            }
        } else if (cmd == "eq") {
            std::string arg1;
            if (iss >> arg1) {
                if (arg1 == "on") {
                    g_blob[OFF_EFFECT_OPT] |= BIT_EQ;
                    push_blob_to_worker();
                    print_status();
                } else if (arg1 == "off") {
                    g_blob[OFF_EFFECT_OPT] &= (uint8_t)~BIT_EQ;
                    push_blob_to_worker();
                    print_status();
                } else {
                    int band = atoi(arg1.c_str());
                    float db = 0.0f;
                    if ((iss >> db) && band >= 0 && band < 10) {
                        if (db < -12.0f) db = -12.0f;
                        if (db > 12.0f) db = 12.0f;
                        memcpy(&g_blob[OFF_EQ_GAINS + band * sizeof(float)], &db, sizeof(float));
                        g_blob[OFF_EFFECT_OPT] |= BIT_EQ;
                        uint32_t hr = push_blob_to_worker();
                        printf("Band %d (%d Hz) = %+.1f dB (hr=0x%08X)\n", band, EQ_FREQS[band], db, hr);
                    } else {
                        printf("Usage: eq <on|off> OR eq <0..9> <-12..+12>\n");
                    }
                }
            }
        } else if (cmd == "preamp") {
            float db = -6.0f;
            if (iss >> db) {
                if (db < -18.0f) db = -18.0f;
                if (db > 6.0f) db = 6.0f;
                g_preampDb = db;
                g_preampLinear = std::pow(10.0f, db / 20.0f);
                printf("Pre-Amp headroom = %+.1f dB\n", db);
            }
        } else if (cmd == "bass") {
            std::string arg1;
            if (iss >> arg1) {
                if (arg1 == "on") {
                    g_blob[OFF_BASS_ACTIVE] = 1;
                    g_blob[OFF_EFFECT_OPT] |= BIT_BASS;
                } else if (arg1 == "off") {
                    g_blob[OFF_BASS_ACTIVE] = 0;
                    g_blob[OFF_EFFECT_OPT] &= (uint8_t)~BIT_BASS;
                } else {
                    float amt = std::max(0.0f, std::min(100.0f, (float)atof(arg1.c_str()))) / 10.0f; // 0..10 native scale
                    g_blob[OFF_BASS_ACTIVE] = (amt > 0.0f) ? 1 : 0;
                    memcpy(&g_blob[OFF_BASS_AMOUNT], &amt, sizeof(float));
                    if (amt > 0.0f) g_blob[OFF_EFFECT_OPT] |= BIT_BASS;
                    else g_blob[OFF_EFFECT_OPT] &= (uint8_t)~BIT_BASS;
                }
                push_blob_to_worker();
                print_status();
            }
        } else if (cmd == "reverb") {
            std::string arg1;
            if (iss >> arg1) {
                if (arg1 == "on") {
                    g_blob[OFF_EFFECT_OPT] |= BIT_REVERB;
                } else if (arg1 == "off") {
                    g_blob[OFF_EFFECT_OPT] &= (uint8_t)~BIT_REVERB;
                } else {
                    int32_t room = atoi(arg1.c_str());
                    memcpy(&g_blob[OFF_REVERB_ROOM], &room, sizeof(int32_t));
                    g_blob[OFF_EFFECT_OPT] |= BIT_REVERB;
                }
                push_blob_to_worker();
                print_status();
            }
        } else if (cmd == "bitdepth") {
            uint32_t b = 32;
            if ((iss >> b) && (b == 16 || b == 24 || b == 32)) {
                g_bitDepth = b;
                configure_pipewire_hardware(targetSink, g_sampleRate, g_bitDepth);
                print_status();
            }
        } else if (cmd == "limiter") {
            std::string arg1;
            if (iss >> arg1) {
                bool on = (arg1 == "on" || arg1 == "1");
                apply_limiter_state(on);
                printf("Savitech DRC + EQ Limiter %s\n", on ? "ON" : "OFF");
                print_status();
            }
        } else if (cmd == "voice") {
            float pct = 0.0f;
            if (iss >> pct) {
                if (pct < 0.0f) pct = 0.0f;
                if (pct > 100.0f) pct = 100.0f;
                float val = pct / 10.0f; // 0..10 native scale
                memcpy(&g_blob[OFF_VOICE_CLARITY], &val, sizeof(val));
                uint32_t hr = push_blob_to_worker();
                printf("Voice Clarity = %.0f%% (%.1f, hr=0x%08X)\n", pct, val, hr);
            }
        } else if (cmd == "mask") {
            std::string hexStr;
            if (iss >> hexStr) {
                uint8_t m = (uint8_t)strtoul(hexStr.c_str(), NULL, 16);
                g_blob[OFF_EFFECT_OPT] = m;
                uint32_t hr = push_blob_to_worker();
                printf("Effect mask = 0x%02X (hr=0x%08X)\n", m, hr);
                print_status();
            }
        } else {
            printf("Unknown command '%s'. Type 'help'.\n", cmd.c_str());
        }
    }

    g_running = false;
    {
        std::lock_guard<std::mutex> lk(g_sockMtx);
        if (g_clientFd >= 0) {
            MsgHeader quitHdr{3, 0};
            send_all(g_clientFd, &quitHdr, sizeof(quitHdr));
            shutdown(g_clientFd, SHUT_RDWR);
            close(g_clientFd);
            g_clientFd = -1;
        }
    }
    if (audioThread.joinable()) audioThread.join();
    pa_simple_free(cap);
    pa_simple_free(play);
    cleanup_null_sink();
    waitpid(workerPid, NULL, 0);
    printf("Cleaned up virtual sink and exited.\n");
    return 0;
}
