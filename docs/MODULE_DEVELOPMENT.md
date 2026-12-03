# Module Development & Integration Guide

This guide explains how to write, wire up, test, and ship a new hardware peripheral module (mouse, keyboard, headset, DAC, controller, or laptop) in **`rog-control`**.

---

## 1. Architecture at a Glance

`rog-control` is a 3-layer suite where **all hardware ownership lives in `rogd`**, while `rogctl` and `rog-control` are thin JSON-RPC clients:

```text
┌───────────────────┐   NDJSON JSON-RPC 2.0    ┌──────────────────────────────┐
│ rog-control (GUI) │◄────────────────────────►│ rogd (systemd --user daemon) │
│  Qt 6 Quick / QML │   $XDG_RUNTIME_DIR/      │  • IpcServer (Unix socket)   │
└───────────────────┘    rog-control.sock      │  • UdevMonitor (USB/hidraw)  │
                                               │  • ConfigStore (atomic JSON) │
┌───────────────────┐   NDJSON JSON-RPC 2.0    │  • AuraSyncHub (RGB bridge)  │
│ rogctl (CLI)      │◄────────────────────────►│  • IDeviceModule registry    │
│  --json / human   │                          │     ├── ClavisAudioModule    │
└───────────────────┘                          │     ├── ChakramXModule       │
                                               │     ├── ZephyrusG14Module    │
                                               │     └── YourNewModule  <───  │
                                               └──────────────────────────────┘
```

### Core Design Rules
1. **Never block the daemon event loop.** `DaemonCore::run()` polls IPC sockets and `udev` on one main thread and ticks modules every `500 ms`. Short HID transfers (`< 200 ms`) are fine inline; anything taking seconds (firmware/calibration/sweeps) must run on a dedicated `std::thread` with `std::mutex` protection (see `ZephyrusG14Module::startCalibration()`).
2. **Never require root.** Hardware access goes through `TAG+="uaccess"` udev rules (`pkgbuild/70-rog-control.rules`) or existing system daemons (`asusd`, `supergfxd`, PipeWire).
3. **Save config atomically.** Always use `ConfigStore::saveAtomic("<module>.json", json)` so power loss never corrupts `~/.config/rog-control/`.
4. **Emit state events on change.** Call `emitEvent_(id(), getStatus())` whenever hardware state changes so both the GUI and any subscribed clients update immediately without polling.

---

## 2. Step-by-Step: Adding a New Peripheral Module

Suppose you are adding support for an **ASUS ROG Azoth** keyboard (`0B05:1A83` wired / `0B05:1A85` 2.4 GHz RF) with module ID `"azoth"`.

### Step 1: Register USB/BLE Identifiers & udev Rules

1. Add VID/PID constants to [`common/device_ids.h`](../common/device_ids.h):
   ```cpp
   // ASUS ROG Azoth Wireless Keyboard
   static constexpr uint16_t PID_AZOTH_WIRED = 0x1A83;
   static constexpr uint16_t PID_AZOTH_RF24  = 0x1A85;
   ```

2. Add `TAG+="uaccess"` rules to [`pkgbuild/70-rog-control.rules`](../pkgbuild/70-rog-control.rules):
   ```udev
   # ASUS ROG Azoth
   KERNEL=="hidraw*", ATTRS{idVendor}=="0b05", ATTRS{idProduct}=="1a83", MODE="0660", TAG+="uaccess"
   KERNEL=="hidraw*", ATTRS{idVendor}=="0b05", ATTRS{idProduct}=="1a85", MODE="0660", TAG+="uaccess"
   SUBSYSTEM=="usb", ATTR{idVendor}=="0b05", ATTR{idProduct}=="1a83", MODE="0660", TAG+="uaccess"
   SUBSYSTEM=="usb", ATTR{idVendor}=="0b05", ATTR{idProduct}=="1a85", MODE="0660", TAG+="uaccess"
   ```

> **Critical udev Rule Ordering:** The rules file **must** remain numbered `< 73` (`70-rog-control.rules`). Systemd's `73-seat-late.rules` processes `TAG+="uaccess"` to grant your active desktop user `rw-` ACLs. Any file numbered `>= 73` (such as `99-...`) runs too late and `MODE="0660"` will lock `rogd` out with `EACCES`.

---

### Step 2: Implement `IDeviceModule` in `rogd`

Create two files under `daemon/src/modules/`:
- `daemon/src/modules/azoth_module.h`
- `daemon/src/modules/azoth_module.cpp`
*(Optionally split low-level HID framing into `azoth_hid.{h,cpp}`, matching `chakram_x_hid.{h,cpp}` and `clavis_hid_led.{h,cpp}`.)*

Every module implements [`IDeviceModule`](../daemon/src/device_module.h):

```cpp
class IDeviceModule {
public:
    virtual ~IDeviceModule() = default;

    virtual std::string id() const = 0;           // e.g. "azoth" (JSON key & event topic)
    virtual std::string displayName() const = 0;  // e.g. "ASUS ROG Azoth"
    virtual std::string rpcPrefix() const = 0;    // e.g. "azoth."

    virtual void initialize(const std::string &configDir, EventEmitFn emitEvent) = 0;
    virtual void shutdown() = 0;
    virtual bool isConnected() const = 0;
    virtual nlohmann::json getStatus() const = 0;

    virtual bool handleRpc(const std::string &method,
                           const nlohmann::json &params,
                           nlohmann::json &result,
                           int &errCode,
                           std::string &errMsg) = 0;

    virtual void applyAuraSync(const AuraState &state) = 0;
    virtual void onHotplug(const std::string &action, uint16_t vid, uint16_t pid,
                           const std::string &subsystem, const std::string &devnode) = 0;
    virtual void onTick() = 0;
};
```

#### Minimal Module Skeleton (`azoth_module.cpp`)

```cpp
#include "azoth_module.h"
#include "../../../common/ipc_protocol.h"

namespace rog {

void AzothModule::initialize(const std::string &configDir, EventEmitFn emitEvent) {
    store_ = std::make_unique<ConfigStore>(configDir);
    emitEvent_ = std::move(emitEvent);
    loadConfig();
    refreshFromHardware();
}

void AzothModule::shutdown() {
    // Join any background threads and close open FDs cleanly.
}

nlohmann::json AzothModule::getStatus() const {
    return {
        {"connected", connected_},
        {"transport", transport_},     // "wired" | "rf24" | "ble" | "disconnected"
        {"batteryPct", batteryPct_},
        {"rgb", {
            {"mode", auraModeToString(rgbMode_)},
            {"color", rgbToHex(r_, g_, b_)},
            {"brightness", brightness_}
        }}
    };
}

bool AzothModule::handleRpc(const std::string &method,
                            const nlohmann::json &params,
                            nlohmann::json &result,
                            int &errCode,
                            std::string &errMsg) {
    if (method == "azoth.get") {
        refreshFromHardware();
        result = getStatus();
        return true;
    }
    if (!connected_) {
        errCode = RPC_DEVICE_OFFLINE;
        errMsg = "ASUS ROG Azoth is not connected";
        return true;
    }
    if (method == "azoth.setRgb") {
        // Validate params, write HID packet, persist config, emit state
        // ...
        saveConfig();
        emitEvent_("azoth", getStatus());
        result = getStatus();
        return true;
    }
    errCode = RPC_METHOD_NOT_FOUND;
    errMsg = "Unknown method: " + method;
    return true;
}

void AzothModule::applyAuraSync(const AuraState &state) {
    if (!connected_) return;
    // Apply unified Aura state to device LEDs; if hardware has no RGB, leave empty.
}

void AzothModule::onHotplug(const std::string &action, uint16_t vid, uint16_t pid,
                            const std::string &subsystem, const std::string &devnode) {
    if (vid != VID_ASUS || (pid != PID_AZOTH_WIRED && pid != PID_AZOTH_RF24)) return;
    refreshFromHardware();
    emitEvent_("azoth", getStatus());
}

void AzothModule::onTick() {
    // Runs every ~500 ms. Throttle battery/sensor polling (e.g. every 10 ticks = 5 s).
}

} // namespace rog
```

---

### Step 3: Register the Module in `rogd`

1. In [`daemon/src/main.cpp`](../daemon/src/main.cpp):
   ```cpp
   #include "modules/azoth_module.h"
   // ...
   daemon.registerModule(std::make_unique<rog::AzothModule>());
   ```

2. In [`daemon/Makefile`](../daemon/Makefile), add the `.cpp` file(s) to `SRCS`:
   ```makefile
   SRCS := \
       ... \
       src/modules/azoth_module.cpp
   ```
   *(Automatic `-MMD -MP` header dependency tracking is already enabled in `daemon/Makefile`, so modifying any `.h` file automatically recompiles every dependent `.o` file.)*

---

### Step 4: Add CLI Commands in `rogctl`

In [`cli/src/main.cpp`](../cli/src/main.cpp):
1. Add usage lines in `printUsage()`.
2. Add a human-readable formatter `printAzothHuman(const json &a)`.
3. Parse `cmd == "azoth"` into JSON-RPC calls (`azoth.get`, `azoth.setRgb`, etc.).
4. Print `res["modules"]["azoth"]` inside `daemon.status` and `azoth.*` responses.

Keep `--json` working automatically for every subcommand so Hyprland keybinds and Waybar widgets can parse `rogctl --json azoth status | jq ...`.

---

### Step 5: Integrate into the Qt 6 Quick GUI (`rog-control`)

1. **Expose the module in [`gui/src/daemon_client.h`](../gui/src/daemon_client.h) and [`daemon_client.cpp`](../gui/src/daemon_client.cpp):**
   - Add `Q_PROPERTY(QVariantMap azoth READ azoth NOTIFY stateChanged)` and `QVariantMap m_azoth;`.
   - Subscribe to `"azoth"` in `DaemonClient::onConnected()`.
   - Populate `m_azoth` in `applyFullStatus()` (`mods["azoth"]`) and `handleMessage()` (`m == "event.azoth"` plus single-call RPC response detection).

2. **Create `gui/src/AzothPage.qml` using the shared Operate-mode design system:**
   - Wrap content in a `Flickable` with a centered `maxWidth: 880` column (`anchors.margins: 28`, `spacing: 18`).
   - Reuse the shared components instead of raw Material controls:
     - `RogSection` — hairline-bordered section container (never nest cards).
     - `RogSettingRow` — label + description left, right-aligned control slot.
     - `RogSegmented` — mutually exclusive choices (profiles, polling rates, modes).
     - `RogSliderRow` — sliders with right-aligned tabular monospace readouts.
     - `RogButton` — flat or `primary: true` buttons with tactile press scale.
     - `RogLightingPanel` — unified RGB control with swatches, hex input, brightness, and Apply button.
   - Register `AzothPage.qml` in [`gui/src/resources.qrc`](../gui/src/resources.qrc).

3. **Wire the tab in [`gui/src/Main.qml`](../gui/src/Main.qml):**
   - Add a sidebar entry in the `Devices` repeater with live status dot & subtitle.
   - Add `AzothPage { }` to the `StackLayout` and add a keyboard shortcut (`Shortcut { sequence: "5"; ... }`).
   - If the device supports RGB, add a status chip for it in [`gui/src/AuraSyncPage.qml`](../gui/src/AuraSyncPage.qml).

> **Qt Quick Traps to Avoid:**
> - Never declare `property bool enabled: true` on a custom `Item`/`Rectangle` component — `Item` already has `enabled` and Qt 6 warns about shadowing it.
> - Always set `preventStealing: true` on any draggable `MouseArea` inside a `Flickable` (see `RogFanCurveEditor.qml`).
> - Never name a `.qml` file after an existing Qt Quick type (always prefix with `Rog...` or `<Device>...`).

---

## 3. Hardware & Protocol Best Practices

### Finding the Right `/dev/hidraw*` Interface
ASUS USB devices typically expose 3–4 HID interfaces (mouse/keyboard input, consumer media keys, and 1–2 vendor control interfaces). Never hardcode `/dev/hidraw0` — scan `/sys/class/hidraw/hidraw*/device/uevent` and match **both** `HID_ID` and `HID_PHYS` (or inspect `report_descriptor` for the vendor Usage Page like `0xFF00` / `0xFF01`):

```sh
for d in /dev/hidraw*; do
  echo "$d: $(grep -E 'HID_ID|HID_PHYS' /sys/class/hidraw/$(basename $d)/device/uevent | tr '\n' ' ')"
done
```

### Linux `hidraw` 64-Byte Report Framing
- For unnumbered 64-byte HID reports (no Report ID in descriptor), prepend `0x00` when calling `write(fd, buf, 65)`.
- Always wait for a response with `poll(&pfd, 1, 200)` before calling `read()` so a busy or sleeping wireless device never blocks `rogd` indefinitely.
- Verify read-only queries (`0x12 ...` on ASUS mice/keyboards) **before** sending any write packets (`0x50` / `0x51`). Never guess calibration or firmware-flash command bytes — always confirm against the Windows HAL/SDK DLL or an existing open-source reference (`libratbag`, `OpenRGB`, `asusctl`).

### Hotplug Self-Healing
On USB unplug (`action == "remove"`), `udev` does not always populate parent `ID_VENDOR_ID` / `ID_MODEL_ID` attributes. Always handle hotplug in `onHotplug()` **and** perform a lightweight presence check in `onTick()` as a fallback so disconnect/reconnect recovery is 100% reliable.

### Coexisting with `asusd` / `supergfxd` / PipeWire
- Never open a HID interface owned by `asusd` (like laptop N-Key `0B05:1866`) for raw writes; shell out or use D-Bus via `asusctl`.
- Wrap external CLI calls (`supergfxctl`, `asusctl`, `pactl`) with `timeout` when talking to system daemons that can stall during hardware transitions.
- Never modify unrelated audio devices (e.g., laptop internal speakers `alsa_output.pci-*`).

---

## 4. JSON-RPC 2.0 Conventions

- **Transport:** Newline-delimited JSON (`\n`-terminated) over `AF_UNIX` `SOCK_STREAM` at `$XDG_RUNTIME_DIR/rog-control.sock`.
- **Method naming:** `<id>.get`, `<id>.set<Feature>`, `<id>.<action>`.
- **Error codes** (defined in [`common/ipc_protocol.h`](../common/ipc_protocol.h)):
  - `RPC_DEVICE_OFFLINE (-32001)` — hardware not currently attached.
  - `RPC_INVALID_PARAMS (-32602)` — out-of-range or missing parameter (always return a clear human-readable message).
  - `RPC_METHOD_NOT_FOUND (-32601)` — unknown method name.
- **Push events:** `{"jsonrpc":"2.0","method":"event.<id>","params":{...}}` emitted automatically by `emitEvent_(id(), getStatus())`.

---

## 5. Testing & Debugging Without Touching Your Live Daemon

You can run a completely isolated test instance of `rogd` and `rogctl` alongside your running user service using environment variables:

```sh
export ROG_CONTROL_SOCKET=/tmp/rog-dev.sock
export ROG_CONTROL_CONFIG_DIR=/tmp/rog-dev-cfg

./daemon/rogd &
./cli/rogctl status --json
./cli/rogctl azoth status --json
```

### Pre-PR Verification Checklist
1. `./bin/build` compiles `savitech`, `rogd`, `rogctl`, and `rog-control` with zero warnings (`-Wall -Wextra`).
2. `./bin/test` passes all offscreen Qt tests with `QT_FORCE_STDERR_LOGGING=1` and **zero QML warnings**.
3. `makepkg -f` in `pkgbuild/` produces a valid Arch package.
4. No personal paths, secrets, or proprietary Windows binaries are committed.
5. Hardware write commands have been verified live on the physical device and safely recover from unplug/replug.
