import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Flickable {
    id: page
    contentWidth: width
    contentHeight: outer.implicitHeight + 48
    clip: true

    property var l: daemon.laptop || ({})
    property bool available: l.connected === true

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

            ColumnLayout {
                spacing: 3
                Label {
                    text: l.model || qsTr("ASUS ROG Zephyrus G14 (GA401IV)")
                    font.pixelSize: 22
                    font.weight: Font.DemiBold
                    color: theme.foreground
                }
                Label {
                    text: qsTr("asus-nb-wmi · asusctl · supergfxctl")
                    font.pixelSize: 12
                    font.family: "monospace"
                    color: theme.muted
                }
            }

            // Inline Telemetry Strip
            RogSection {
                title: qsTr("Live Telemetry")

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 0

                    Repeater {
                        model: [
                            { k: qsTr("CPU"),      v: (l.cpuTempC || 0) + " °C",  s: (l.cpuFanRpm || 0) + " RPM" },
                            { k: qsTr("GPU"),      v: (l.gpuTempC || 0) + " °C",  s: (l.gpuFanRpm || 0) + " RPM" },
                            { k: qsTr("Battery"),  v: (l.batteryPct || 0) + "%",  s: (l.batteryStatus || "") + " · Limit " + (l.chargeLimit || 80) + "%" },
                            { k: qsTr("Graphics"), v: l.gpuMode || "Hybrid",      s: (l.powerW || 0) + " W" }
                        ]
                        Item {
                            Layout.fillWidth: true
                            implicitHeight: 74

                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 14
                                spacing: 2
                                Label { text: modelData.k; font.pixelSize: 11; color: theme.muted }
                                Label {
                                    text: modelData.v
                                    font.pixelSize: 17
                                    font.weight: Font.DemiBold
                                    font.family: "monospace"
                                    color: theme.foreground
                                }
                                Label { text: modelData.s; font.pixelSize: 11; color: theme.muted; elide: Text.ElideRight; Layout.fillWidth: true }
                            }

                            Rectangle {
                                visible: index < 3
                                anchors.top: parent.top
                                anchors.bottom: parent.bottom
                                anchors.right: parent.right
                                anchors.topMargin: 12
                                anchors.bottomMargin: 12
                                width: 1
                                color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08)
                            }
                        }
                    }
                }
            }

            // Interactive X/Y Fan Curve Control
            RogFanCurveEditor {
                available: page.available
                activeProfile: l.profile || "balanced"
                cpuTempC: l.cpuTempC || 0
                gpuTempC: l.gpuTempC || 0
                cpuFanRpm: l.cpuFanRpm || 0
                gpuFanRpm: l.gpuFanRpm || 0
                fanCurves: l.fanCurves || ({})
                activeFanPreset: l.activeFanPreset || "balanced"
                customFanPresets: l.customFanPresets || ({})
                fanCalibration: l.fanCalibration || ({})
                onApplyCurve: function(fan, enabled, points) {
                    daemon.call("laptop.setFanCurve", {
                        "profile": l.profile || "balanced",
                        "fan": fan,
                        "enabled": enabled,
                        "points": points
                    })
                }
                onApplyPreset: function(name, fan) {
                    daemon.call("laptop.applyFanPreset", { "name": name, "fan": fan })
                }
                onSavePreset: function(name, fan, points) {
                    daemon.call("laptop.saveFanPreset", { "name": name, "fan": fan, "points": points })
                }
                onDeletePreset: function(name) {
                    daemon.call("laptop.deleteFanPreset", { "name": name })
                }
                onCalibrateRequested: daemon.call("laptop.calibrateFans", {})
                onResetCurves: daemon.call("laptop.setFanCurve", { "reset": true })
            }

            // Performance, Power & White Keyboard Backlight
            RogSection {
                title: qsTr("Performance & Power")

                RogSettingRow {
                    label: qsTr("Thermal Profile")
                    description: qsTr("Controls ACPI platform profile and fan acoustics via asusctl")
                    RogSegmented {
                        enabled: page.available
                        items: [
                            { label: qsTr("Silent"), value: "silent" },
                            { label: qsTr("Balanced"), value: "balanced" },
                            { label: qsTr("Turbo"), value: "turbo" }
                        ]
                        currentValue: l.profile || "balanced"
                        onSelected: function(v) { daemon.call("laptop.setProfile", { "profile": v }) }
                    }
                }

                RogSettingRow {
                    label: qsTr("Battery Charge Limit")
                    description: qsTr("Extends battery lifespan when plugged in")
                    RogSegmented {
                        enabled: page.available
                        items: [
                            { label: "60%", value: 60 },
                            { label: "80%", value: 80 },
                            { label: "100%", value: 100 }
                        ]
                        currentValue: l.chargeLimit || 80
                        onSelected: function(v) { daemon.call("laptop.setChargeLimit", { "limit": v }) }
                    }
                }

                RogSettingRow {
                    label: qsTr("Keyboard Backlight")
                    description: qsTr("GA401IV white keyboard backlight brightness")
                    RogSegmented {
                        enabled: page.available
                        items: [
                            { label: qsTr("Off"), value: "off" },
                            { label: qsTr("Low"), value: "low" },
                            { label: qsTr("Med"), value: "med" },
                            { label: qsTr("High"), value: "high" }
                        ]
                        currentValue: l.backlight || "med"
                        onSelected: function(v) { daemon.call("laptop.setBacklight", { "level": v }) }
                    }
                }

                RogSettingRow {
                    divider: false
                    label: qsTr("GPU Mode")
                    description: qsTr("Requires logout or reboot; switching unbinds the NVIDIA dGPU")
                    RogSegmented {
                        enabled: page.available
                        items: [
                            { label: qsTr("Integrated"), value: "integrated" },
                            { label: qsTr("Hybrid"), value: "hybrid" }
                        ]
                        currentValue: (l.gpuMode || "hybrid").toLowerCase()
                        onSelected: function(v) {
                            gpuConfirmDialog.targetMode = v.charAt(0).toUpperCase() + v.slice(1)
                            gpuConfirmDialog.open()
                        }
                    }
                }
            }
        }
    }

    Dialog {
        id: gpuConfirmDialog
        property string targetMode: ""
        title: qsTr("Switch GPU Mode to %1?").arg(targetMode)
        modal: true
        anchors.centerIn: Overlay.overlay
        standardButtons: Dialog.Yes | Dialog.Cancel

        Label {
            text: qsTr("Switching GPU mode via supergfxctl unbinds the NVIDIA dGPU and may terminate your graphical session.\nSave your work before continuing, then reboot.")
            wrapMode: Text.WordWrap
            color: theme.foreground
        }

        onAccepted: daemon.call("laptop.setGpuMode", { "mode": targetMode.toLowerCase() })
    }
}
