#pragma once

#include <cstdint>
#include <functional>
#include <string>

struct udev;
struct udev_monitor;
struct udev_device;

namespace rog {

using HotplugCallback = std::function<void(const std::string &action,
                                           uint16_t vid,
                                           uint16_t pid,
                                           const std::string &subsystem,
                                           const std::string &devnode)>;

class UdevMonitor {
public:
    UdevMonitor();
    ~UdevMonitor();

    bool start(HotplugCallback cb);
    void stop();
    int fd() const;
    void handleReadable();
    void scanExisting();

private:
    static bool extractVidPid(::udev_device *dev, uint16_t &vid, uint16_t &pid);

    struct udev *udev_ = nullptr;
    struct udev_monitor *mon_ = nullptr;
    int fd_ = -1;
    HotplugCallback cb_;
};

} // namespace rog
