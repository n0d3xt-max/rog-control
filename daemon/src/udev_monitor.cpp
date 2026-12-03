#include "udev_monitor.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <libudev.h>

#include "../../common/device_ids.h"

namespace rog {

UdevMonitor::UdevMonitor() = default;

UdevMonitor::~UdevMonitor() {
    stop();
}

bool UdevMonitor::start(HotplugCallback cb) {
    cb_ = std::move(cb);
    udev_ = udev_new();
    if (!udev_) return false;

    mon_ = udev_monitor_new_from_netlink(udev_, "udev");
    if (!mon_) {
        stop();
        return false;
    }
    udev_monitor_filter_add_match_subsystem_devtype(mon_, "usb", "usb_device");
    udev_monitor_filter_add_match_subsystem_devtype(mon_, "hidraw", nullptr);
    if (udev_monitor_enable_receiving(mon_) < 0) {
        stop();
        return false;
    }
    fd_ = udev_monitor_get_fd(mon_);
    return fd_ >= 0;
}

void UdevMonitor::stop() {
    if (mon_) {
        udev_monitor_unref(mon_);
        mon_ = nullptr;
    }
    if (udev_) {
        udev_unref(udev_);
        udev_ = nullptr;
    }
    fd_ = -1;
}

int UdevMonitor::fd() const {
    return fd_;
}

bool UdevMonitor::extractVidPid(struct udev_device *dev, uint16_t &vid, uint16_t &pid) {
    if (!dev) return false;
    // Try direct usb_device attributes first
    const char *v = udev_device_get_sysattr_value(dev, "idVendor");
    const char *p = udev_device_get_sysattr_value(dev, "idProduct");
    if (v && p) {
        vid = static_cast<uint16_t>(std::strtoul(v, nullptr, 16));
        pid = static_cast<uint16_t>(std::strtoul(p, nullptr, 16));
        return true;
    }
    // For hidraw, walk parent usb_device or parse HID_ID from hid parent
    struct udev_device *usb = udev_device_get_parent_with_subsystem_devtype(dev, "usb", "usb_device");
    if (usb) {
        v = udev_device_get_sysattr_value(usb, "idVendor");
        p = udev_device_get_sysattr_value(usb, "idProduct");
        if (v && p) {
            vid = static_cast<uint16_t>(std::strtoul(v, nullptr, 16));
            pid = static_cast<uint16_t>(std::strtoul(p, nullptr, 16));
            return true;
        }
    }
    // BLE HID devices have HID_ID=0005:00000B05:00001A1C on the hid parent
    struct udev_device *hid = udev_device_get_parent_with_subsystem_devtype(dev, "hid", nullptr);
    if (hid) {
        const char *hidId = udev_device_get_property_value(hid, "HID_ID");
        if (hidId) {
            unsigned bus = 0, hv = 0, hp = 0;
            if (std::sscanf(hidId, "%x:%x:%x", &bus, &hv, &hp) == 3) {
                vid = static_cast<uint16_t>(hv);
                pid = static_cast<uint16_t>(hp);
                return true;
            }
        }
    }
    return false;
}

void UdevMonitor::handleReadable() {
    if (!mon_) return;
    struct udev_device *dev = udev_monitor_receive_device(mon_);
    if (!dev) return;

    const char *action = udev_device_get_action(dev);
    const char *subsys = udev_device_get_subsystem(dev);
    const char *devnode = udev_device_get_devnode(dev);
    uint16_t vid = 0, pid = 0;
    bool hasIds = extractVidPid(dev, vid, pid);

    // On "remove", parent sysattrs may already be gone; check udev properties as fallback
    if (!hasIds) {
        const char *pv = udev_device_get_property_value(dev, "ID_VENDOR_ID");
        const char *pp = udev_device_get_property_value(dev, "ID_MODEL_ID");
        if (pv && pp) {
            vid = static_cast<uint16_t>(std::strtoul(pv, nullptr, 16));
            pid = static_cast<uint16_t>(std::strtoul(pp, nullptr, 16));
            hasIds = true;
        }
    }

    if (hasIds && vid == VID_ASUS && cb_ && action && subsys) {
        cb_(action, vid, pid, subsys, devnode ? devnode : "");
    }
    udev_device_unref(dev);
}

void UdevMonitor::scanExisting() {
    if (!udev_ || !cb_) return;
    const char *subsystems[] = {"usb", "hidraw"};
    for (const char *sub : subsystems) {
        struct udev_enumerate *en = udev_enumerate_new(udev_);
        if (!en) continue;
        udev_enumerate_add_match_subsystem(en, sub);
        if (std::strcmp(sub, "usb") == 0) {
            udev_enumerate_add_match_property(en, "DEVTYPE", "usb_device");
        }
        udev_enumerate_scan_devices(en);
        struct udev_list_entry *entry = nullptr;
        udev_list_entry_foreach(entry, udev_enumerate_get_list_entry(en)) {
            const char *syspath = udev_list_entry_get_name(entry);
            struct udev_device *dev = udev_device_new_from_syspath(udev_, syspath);
            if (!dev) continue;
            uint16_t vid = 0, pid = 0;
            if (extractVidPid(dev, vid, pid) && vid == VID_ASUS) {
                const char *devnode = udev_device_get_devnode(dev);
                cb_("add", vid, pid, sub, devnode ? devnode : "");
            }
            udev_device_unref(dev);
        }
        udev_enumerate_unref(en);
    }
}

} // namespace rog
