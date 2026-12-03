#include "config_store.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <unistd.h>

namespace fs = std::filesystem;

namespace rog {

ConfigStore::ConfigStore(std::string dir) : dir_(std::move(dir)) {
    std::error_code ec;
    fs::create_directories(dir_, ec);
}

bool ConfigStore::load(const std::string &filename, nlohmann::json &out) const {
    fs::path p = fs::path(dir_) / filename;
    std::ifstream ifs(p);
    if (!ifs.is_open()) return false;
    try {
        ifs >> out;
        return true;
    } catch (...) {
        return false;
    }
}

bool ConfigStore::saveAtomic(const std::string &filename, const nlohmann::json &data) const {
    std::error_code ec;
    fs::create_directories(dir_, ec);
    fs::path target = fs::path(dir_) / filename;
    fs::path tmp = target;
    tmp += ".tmp." + std::to_string(getpid());

    std::string serialized = data.dump(2) + "\n";
    FILE *fp = std::fopen(tmp.c_str(), "wb");
    if (!fp) return false;
    size_t written = std::fwrite(serialized.data(), 1, serialized.size(), fp);
    std::fflush(fp);
    fsync(fileno(fp));
    std::fclose(fp);
    if (written != serialized.size()) {
        fs::remove(tmp, ec);
        return false;
    }
    fs::rename(tmp, target, ec);
    if (ec) {
        fs::remove(tmp, ec);
        return false;
    }
    return true;
}

} // namespace rog
