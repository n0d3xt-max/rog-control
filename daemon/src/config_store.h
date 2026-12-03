#pragma once

#include <nlohmann/json.hpp>
#include <string>

namespace rog {

class ConfigStore {
public:
    explicit ConfigStore(std::string dir);

    bool load(const std::string &filename, nlohmann::json &out) const;
    bool saveAtomic(const std::string &filename, const nlohmann::json &data) const;
    const std::string &dir() const { return dir_; }

private:
    std::string dir_;
};

} // namespace rog
