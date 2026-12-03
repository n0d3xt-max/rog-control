import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Flickable {
    id: page
    contentWidth: width
    contentHeight: outer.implicitHeight + 48
    clip: true

    property var m: daemon.chakram || ({})
    property bool connected: m.connected === true
    property var dpiX: m.dpiX || [400, 800, 1600, 3200]
    property int maxPoll: m.maxPollingHz || 1000

    Item {
        id: outer
        width: Math.min(parent.width, 880)
        anchors.horizontalCenter: parent.horizontalCenter
        implicitHeight: col.implicitHeight + 40

        ColumnLayout {
            id: col
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.margins: 28
            y: 24
            spacing: 18

            // Header + Onboard Profile Selector
            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3
                    Label {
                        text: qsTr("ASUS ROG Chakram X")
                        font.pixelSize: 22
                        font.weight: Font.DemiBold
                        color: theme.foreground
                    }
                    Label {
                        text: page.connected
                            ? qsTr("Transport: %1  ·  Battery: %2%%3  ·  Max Polling: %4 Hz")
                                  .arg((m.transport || "rf24").toUpperCase())
                                  .arg(m.batteryPct || 0)
                                  .arg(m.charging === true ? qsTr(" (Charging)") : "")
                                  .arg(page.maxPoll)
                            : qsTr("Disconnected · Connect via USB-C, 2.4 GHz dongle, or Bluetooth")
                        font.pixelSize: 12
                        font.family: "monospace"
                        color: page.connected ? "#4ADE80" : theme.muted
                    }
                }

                RogSegmented {
                    enabled: page.connected
                    items: [
                        { label: "P1", value: 1 },
                        { label: "P2", value: 2 },
                        { label: "P3", value: 3 },
                        { label: "P4", value: 4 },
                        { label: "P5", value: 5 }
                    ]
                    currentValue: m.activeProfile || 1
                    onSelected: function(v) { daemon.call("chakram.setProfile", { "active": v }) }
                }
            }

            // DPI Stages
            RogSection {
                title: qsTr("AimPoint 36,000 DPI Sensor")
                subtitle: qsTr("· Active Stage %1").arg(m.activeDpiStage || 1)

                RogSettingRow {
                    label: qsTr("Independent X/Y DPI")
                    description: qsTr("Allow different horizontal and vertical sensitivity per stage")
                    Switch {
                        checked: m.independentXY === true
                        enabled: page.connected
                        Material.accent: theme.accent
                        onToggled: daemon.call("chakram.setPerformance", { "independentXY": checked })
                    }
                }

                Repeater {
                    model: 4
                    RogSliderRow {
                        divider: index < 3
                        label: ((m.activeDpiStage || 1) === (index + 1) ? "● " : "") + qsTr("DPI Stage %1").arg(index + 1)
                        valueText: (page.dpiX[index] || 800) + " DPI"
                        from: 100; to: 36000; stepSize: 50
                        value: Number(page.dpiX[index] || 800)
                        enabled: page.connected
                        onMoved: function(v) {
                            daemon.call("chakram.setPerformance", {
                                "stage": index + 1,
                                "dpi": Math.round(v / 50) * 50
                            })
                        }
                    }
                }
            }

            // Polling, Debounce & Surface
            RogSection {
                title: qsTr("Performance & Surface")

                RogSettingRow {
                    label: qsTr("Polling Rate")
                    description: page.maxPoll >= 8000
                        ? qsTr("Wired USB-C active — up to 8,000 Hz unlocked")
                        : qsTr("2.4 GHz wireless — up to 1,000 Hz (plug USB-C for 2k–8k Hz)")
                    RogSegmented {
                        enabled: page.connected
                        items: [
                            { label: "125",  value: 125,  enabled: true },
                            { label: "250",  value: 250,  enabled: true },
                            { label: "500",  value: 500,  enabled: true },
                            { label: "1k",   value: 1000, enabled: true },
                            { label: "2k",   value: 2000, enabled: page.maxPoll >= 2000 },
                            { label: "4k",   value: 4000, enabled: page.maxPoll >= 4000 },
                            { label: "8k",   value: 8000, enabled: page.maxPoll >= 8000 }
                        ]
                        currentValue: m.pollingHz || 1000
                        onSelected: function(v) { daemon.call("chakram.setPerformance", { "pollingHz": v }) }
                    }
                }

                RogSliderRow {
                    label: qsTr("Button Response")
                    valueText: (m.debounceMs || 12) + " ms"
                    from: 4; to: 32; stepSize: 4
                    value: m.debounceMs || 12
                    enabled: page.connected
                    onMoved: function(v) { daemon.call("chakram.setPerformance", { "debounceMs": Math.round(v) }) }
                }

                RogSliderRow {
                    label: qsTr("Angle Tuning")
                    valueText: (m.angleTune || 0) + "°"
                    from: -30; to: 30; stepSize: 1
                    value: m.angleTune || 0
                    enabled: page.connected
                    onMoved: function(v) { daemon.call("chakram.setPerformance", { "angleTune": Math.round(v) }) }
                }

                RogSettingRow {
                    label: qsTr("Angle Snapping")
                    description: qsTr("Smooths slight horizontal or vertical hand jitter")
                    Switch {
                        checked: m.angleSnap === true
                        enabled: page.connected
                        Material.accent: theme.accent
                        onToggled: daemon.call("chakram.setPerformance", { "angleSnap": checked })
                    }
                }

                RogSettingRow {
                    divider: false
                    label: qsTr("Lift-Off Distance")
                    description: qsTr("Height at which the optical sensor stops tracking")
                    RogSegmented {
                        enabled: page.connected
                        items: [
                            { label: qsTr("Low"), value: "low" },
                            { label: qsTr("High"), value: "high" }
                        ]
                        currentValue: m.lod || "low"
                        onSelected: function(v) { daemon.call("chakram.setSurface", { "lod": v }) }
                    }
                }
            }

            // Joystick & Power
            RogSection {
                title: qsTr("Joystick & Power")

                RogSettingRow {
                    label: qsTr("Detachable Joystick")
                    description: qsTr("Switch between 256-level analog thumbstick and 4-way digital bindings")
                    RogSegmented {
                        enabled: page.connected
                        items: [
                            { label: qsTr("Analog"), value: "analog" },
                            { label: qsTr("Digital 4-Way"), value: "digital" }
                        ]
                        currentValue: (m.joystick && m.joystick.mode) ? m.joystick.mode : "analog"
                        onSelected: function(v) { daemon.call("chakram.setJoystick", { "mode": v }) }
                    }
                }

                RogSettingRow {
                    label: qsTr("Idle Sleep Timeout")
                    description: qsTr("Put wireless sensor to sleep after inactivity")
                    ComboBox {
                        implicitWidth: 128
                        enabled: page.connected
                        model: ["1 min", "2 min", "3 min", "5 min", "10 min", "Never"]
                        property var mins: [1, 2, 3, 5, 10, 0]
                        currentIndex: Math.max(0, mins.indexOf(m.sleepMin !== undefined ? m.sleepMin : 5))
                        onActivated: daemon.call("chakram.setPower", { "sleepMin": mins[currentIndex] })
                    }
                }

                RogSliderRow {
                    divider: false
                    label: qsTr("Low Battery Alert")
                    valueText: (m.lowBatteryPct || 20) + "%"
                    from: 10; to: 50; stepSize: 5
                    value: m.lowBatteryPct || 20
                    enabled: page.connected
                    onMoved: function(v) { daemon.call("chakram.setPower", { "lowBatteryPct": Math.round(v) }) }
                }
            }

            // 3-Zone Aura RGB
            RogLightingPanel {
                title: qsTr("3-Zone Aura RGB")
                enabled: page.connected
                showZoneSelector: true
                modes: ["static", "breathing", "cycle", "rainbow", "reactive", "off"]
                applyText: qsTr("Apply Mouse RGB")
                onApplyRequested: function(zone, mode, color, brightness) {
                    daemon.call("chakram.setRgb", {
                        "zone": zone,
                        "mode": mode,
                        "color": color,
                        "brightness": brightness
                    })
                }
            }
        }
    }
}
