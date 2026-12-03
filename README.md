# rog-control — Modular ASUS ROG Linux Control Suite

A clean 3-layer Linux control suite for the ASUS ROG hardware ecosystem:

- **`rogd`** — Background `systemd --user` C++17 daemon with `libudev` hotplug detection, atomic config persistence (`~/.config/rog-control/`), Unix-socket JSON-RPC 2.0 IPC, pluggable `IDeviceModule` drivers, and cross-device Aura Sync.
- **`rogctl`** — Scriptable CLI with `--json` output for Hyprland keybinds and Waybar widgets.
- **`rog-control`** — Native C++ / Qt 6 Quick desktop app designed for Omarchy (Material Dark, live `~/.local/state/omarchy/current/theme/colors.toml` accent & Hyprland rounding, keyboard-driven navigation).

---

## Architecture

```mermaid
flowchart TB
    GUI["rog-control\n(Qt 6 Quick GUI)"] <-->|"NDJSON JSON-RPC 2.0\n$XDG_RUNTIME_DIR/rog-control.sock"| IPC["rogd\n(systemd --user daemon)"]
    CLI["rogctl\n(CLI + --json)"] <-->|"NDJSON JSON-RPC 2.0"| IPC
    IPC --> M1["ClavisAudioModule\n0B05:195B / 19A8"]
    IPC --> M2["ChakramXModule\n0B05:1A18 / 1A1A / 1A1C"]
    IPC --> M3["ZephyrusG14Module\nasus-nb-wmi / asusctl"]
    IPC --> Aura["AuraSyncHub\nCross-Device RGB"]
```

---

## Supported Hardware & Status

| Device | USB VID:PID / Interface | Verified Features |
|---|---|---|
| **ASUS ROG Clavis** (ESS 9281 PRO Quad DAC) | `0B05:195B`, `0B05:19A8` | Live `16 / 24 / 32-bit` USB Altset switching (no DSP restart), `44.1–384 kHz` PipeWire clock locking, Bit-Perfect / MQA Direct bypass, Savitech 3DAR DSP (10-band EQ, presets, Virtual 7.1, Bass Boost, Voice Clarity, Room Reverb, Anti-Clipping DRC + EQ Limiter + Pre-Amp), live `/proc/asound` telemetry, ALSA Mic Mute/Gain, onboard Intelligo hardware AI Noise-Canceling Mic (`0x80 0x00 0xBA`) + PipeWire RNNoise filter-chain, Aura RGB (`0x51 0x28` / `0x50 0x55`), automatic hotplug & anti-loop stream pinning. |
| **ASUS ROG Chakram X** (Tri-Mode Mouse) | `0B05:1A18` (Wired), `0B05:1A1A` (2.4G RF), `0B05:1A1C` (BLE) | Direct 64-byte vendor HID (`Usage Page 0xFF01`, `input0`): 5 onboard profiles, 4 DPI stages (`100–36,000` in 50 DPI steps, independent X/Y), wired-gated polling (`125–1000 Hz` wireless, up to `8000 Hz` wired), debounce (`4–32 ms`), angle snap/tune (`-30°..+30°`), live battery % & low-battery alert, idle sleep, 3-zone Aura RGB (Logo, Scroll, Underglow). *(Button/macro bindings & joystick settings are persisted in `~/.config/rog-control/chakram_x.json`.)* |
| **ASUS ROG Zephyrus G14 (`GA401IV`)** | `asus-nb-wmi`, `hwmon`, `asusctl`, `supergfxctl` | Interactive 8-point X/Y CPU & GPU Fan Curve editor with live temperature cursor, Thermal profiles (`Silent / Balanced / Turbo`), Battery charge limit (`60% / 80% / 100%`), White keyboard backlight (`Off / Low / Med / High`), GPU mode switching (`Integrated / Hybrid` with confirmation), live `hwmon` telemetry. |

---

## Savitech 3DAR Runtime Assets (ROG Clavis)

This repository does **not** redistribute proprietary ASUS/Savitech binaries. To enable the Savitech 3DAR playback DSP on Linux via the included Winelib COM APO host (`savitech/savitech_worker.exe.so`), copy these two files from your own Windows ASUS Armoury Crate / ROG Clavis installation into `~/.local/share/rog-control/savitech/`:

- `LhdcXAsusUsbApo.dll`
- `AsusDefault.3dar`

*(You can also place them in `/usr/share/rog-control/savitech/` or override the directory with `ROG_SAVITECH_DATA_DIR`.)*

---

## Build, Test & Install (Arch Linux / Omarchy)

### Dependencies
- Build: `base-devel`, `nlohmann-json`, `qt6-base`, `qt6-declarative`, `qt6-wayland`, `wine`, `libpulse`, `systemd-libs`
- Optional: `asusctl`, `supergfxctl`, `noise-suppression-for-voice` (PipeWire RNNoise LADSPA plugin)

```sh
./bin/build      # Builds savitech, rogd, rogctl, and gui/build/rog-control
./bin/test       # Runs offscreen Qt Test suite
./bin/install    # Builds & installs Arch package via makepkg -fsi
```

### Enable Non-Root udev Rules & User Service

```sh
sudo udevadm control --reload-rules && sudo udevadm trigger --subsystem-match=hidraw
systemctl --user enable --now rogd.service
```

---

## Keyboard Shortcuts (`rog-control`)

| Key | Action |
|---|---|
| `1` / `2` / `3` / `4` | Switch between Clavis, Chakram X, Zephyrus G14, and Aura Sync |
| `B` | Toggle Clavis Bit-Perfect / MQA Direct Bypass |
| `M` | Toggle Clavis Microphone Mute |
| `R` | Refresh all hardware telemetry |
| `?` | Show shortcut overlay |
| `Q` | Quit |

---

## CLI Examples (`rogctl`)

```sh
rogctl status --json
rogctl clavis format 32 48000
rogctl clavis preset music
rogctl clavis bypass on
rogctl clavis rgb static "#00FFD0" 100
rogctl chakram dpi 2 1600
rogctl chakram polling 1000
rogctl laptop profile balanced
rogctl laptop charge-limit 80
rogctl laptop fan-curve cpu on "30c:0%,45c:15%,55c:30%,65c:45%,75c:60%,85c:75%,92c:90%,98c:100%"
rogctl aura sync on && rogctl aura set static "#FF0040" 100
```

## Adding New Peripherals

Want to add support for another ASUS ROG mouse, keyboard, headset, DAC, or laptop? See the complete [Module Development & Integration Guide](docs/MODULE_DEVELOPMENT.md) covering `IDeviceModule`, `udev` rules, HIDRAW framing, JSON-RPC 2.0, `rogctl`, and Qt 6 Quick UI integration.

## License

MIT — see [LICENSE](LICENSE).
