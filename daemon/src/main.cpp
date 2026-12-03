#include <csignal>
#include <cstdio>
#include <memory>

#include "../../common/ipc_protocol.h"
#include "daemon_core.h"
#include "modules/chakram_x_module.h"
#include "modules/clavis_audio_module.h"
#include "modules/zephyrus_g14_module.h"

namespace {
rog::DaemonCore *g_daemon = nullptr;

void onSignal(int) {
    if (g_daemon) g_daemon->stop();
}
} // namespace

int main() {
    std::setvbuf(stderr, nullptr, _IONBF, 0);
    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);
    std::signal(SIGPIPE, SIG_IGN);

    rog::DaemonCore daemon(rog::defaultSocketPath(), rog::defaultConfigDir());
    g_daemon = &daemon;

    daemon.registerModule(std::make_unique<rog::ClavisAudioModule>());
    daemon.registerModule(std::make_unique<rog::ChakramXModule>());
    daemon.registerModule(std::make_unique<rog::ZephyrusG14Module>());

    if (!daemon.start()) {
        return 1;
    }
    daemon.run();
    g_daemon = nullptr;
    return 0;
}
