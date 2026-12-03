import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Flickable {
    id: page
    contentWidth: width
    contentHeight: outer.implicitHeight + 48
    clip: true

    property var c: daemon.clavis || ({})
    property bool connected: c.connected === true
    property bool dspActive: connected && c.bypass !== true
    property var eqGains: c.eq || [0, 0, 0, 0, 0, 0, 0, 0, 0, 0]
    property var eqLabels: ["32", "64", "125", "250", "500", "1k", "2k", "4k", "8k", "16k"]
    property var rateList: [44100, 48000, 88200, 96000, 176400, 192000, 352800, 384000]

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

            // Clean Page Header
            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3
                    Label {
                        text: qsTr("ASUS ROG Clavis")
                        font.pixelSize: 22
                        font.weight: Font.DemiBold
                        color: theme.foreground
                    }
                    Label {
                        text: c.telemetry ? c.telemetry.text : qsTr("ESS 9281 PRO Quad DAC · Waiting for device")
                        font.pixelSize: 12
                        font.family: "monospace"
                        color: (c.telemetry && c.telemetry.running) ? "#4ADE80" : theme.muted
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                }

                RogButton {
                    text: qsTr("Route Audio Here")
                    primary: true
                    enabled: page.connected
                    onClicked: daemon.call("clavis.setDefaultOutput", {})
                }
            }

            // DAC & Output Format
            RogSection {
                title: qsTr("DAC Output")

                RogSettingRow {
                    label: qsTr("Bit Depth")
                    description: qsTr("Switches USB Audio Class 2.0 Altset live without restarting DSP")
                    RogSegmented {
                        enabled: page.connected
                        items: [
                            { label: "16-bit", value: 16 },
                            { label: "24-bit", value: 24 },
                            { label: "32-bit", value: 32 }
                        ]
                        currentValue: c.bitDepth || 32
                        onSelected: function(v) { daemon.call("clavis.setFormat", { "bitDepth": v }) }
                    }
                }

                RogSettingRow {
                    label: qsTr("Sample Rate")
                    description: qsTr("Locks PipeWire clock and Savitech 3DAR to the native hardware rate")
                    ComboBox {
                        implicitWidth: 148
                        enabled: page.connected
                        model: ["44.1 kHz", "48 kHz", "88.2 kHz", "96 kHz", "176.4 kHz", "192 kHz", "352.8 kHz", "384 kHz"]
                        currentIndex: Math.max(0, page.rateList.indexOf(c.sampleRate || 48000))
                        onActivated: daemon.call("clavis.setFormat", { "sampleRate": page.rateList[currentIndex] })
                    }
                }

                RogSettingRow {
                    label: qsTr("Bit-Perfect / MQA Direct")
                    description: qsTr("Bypasses Savitech DSP, preamp, and limiter to feed ESS 9281 PRO directly")
                    Switch {
                        checked: c.bypass === true
                        enabled: page.connected
                        Material.accent: theme.accent
                        onToggled: daemon.call("clavis.setBypass", { "enabled": checked })
                    }
                }

                RogSettingRow {
                    divider: false
                    label: qsTr("Anti-Clipping Protection")
                    description: qsTr("Savitech internal DRC, EQ peak limiter, and soft-knee brickwall ceiling")
                    Switch {
                        checked: c.limiter !== false
                        enabled: page.dspActive
                        Material.accent: theme.accent
                        onToggled: daemon.call("clavis.setDsp", { "limiter": checked })
                    }
                }
            }

            // Presets & 10-Band Parametric EQ
            RogSection {
                title: qsTr("Equalizer")
                subtitle: c.preset ? ("· " + c.preset) : ""

                RogSettingRow {
                    label: qsTr("Preset")
                    description: qsTr("Quick tuning profiles for music, gaming, and voice")
                    RogSegmented {
                        enabled: page.dspActive
                        items: [
                            { label: qsTr("Flat"), value: "flat" },
                            { label: qsTr("Music"), value: "music" },
                            { label: qsTr("Gaming"), value: "gaming" },
                            { label: qsTr("FPS"), value: "fps" },
                            { label: qsTr("Movie"), value: "movie" },
                            { label: qsTr("Bass"), value: "bass" },
                            { label: qsTr("Vocal"), value: "vocal" }
                        ]
                        currentValue: c.preset || "music"
                        onSelected: function(v) { daemon.call("clavis.setPreset", { "name": v }) }
                    }
                }

                RogSettingRow {
                    label: qsTr("10-Band Parametric EQ")
                    description: qsTr("±12 dB per band (32 Hz – 16 kHz)")
                    RowLayout {
                        spacing: 10
                        RogButton {
                            text: qsTr("Reset Flat")
                            enabled: page.dspActive
                            onClicked: daemon.call("clavis.setEq", { "gains": [0,0,0,0,0,0,0,0,0,0] })
                        }
                        Switch {
                            checked: c.eqEnabled === true
                            enabled: page.dspActive
                            Material.accent: theme.accent
                            onToggled: daemon.call("clavis.setEq", { "enabled": checked })
                        }
                    }
                }

                // Clean EQ Fader Bank with 0 dB Centerline
                Item {
                    Layout.fillWidth: true
                    implicitHeight: 196

                    // Subtle 0 dB horizontal reference line
                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.leftMargin: 24
                        anchors.rightMargin: 24
                        y: 96
                        height: 1
                        color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.1)
                    }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 18
                        anchors.rightMargin: 18
                        anchors.topMargin: 12
                        anchors.bottomMargin: 14
                        spacing: 4

                        Repeater {
                            model: 10
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 4

                                Label {
                                    Layout.alignment: Qt.AlignHCenter
                                    property real g: Number(page.eqGains[index] || 0)
                                    text: (g > 0 ? "+" : "") + g.toFixed(1)
                                    font.pixelSize: 11
                                    font.family: "monospace"
                                    color: g === 0 ? theme.muted : theme.accent
                                }

                                Slider {
                                    Layout.alignment: Qt.AlignHCenter
                                    orientation: Qt.Vertical
                                    implicitHeight: 128
                                    from: -12.0; to: 12.0; stepSize: 0.5
                                    value: Number(page.eqGains[index] || 0)
                                    enabled: page.dspActive
                                    Material.accent: theme.accent
                                    onMoved: daemon.call("clavis.setEq", { "band": index, "gainDb": value })
                                }

                                Label {
                                    Layout.alignment: Qt.AlignHCenter
                                    text: page.eqLabels[index]
                                    font.pixelSize: 11
                                    color: theme.muted
                                }
                            }
                        }
                    }
                }
            }

            // Savitech 3DAR Effects
            RogSection {
                title: qsTr("Savitech 3DAR Spatial & Enhancement")

                RogSettingRow {
                    label: qsTr("Virtual 7.1 Surround")
                    description: qsTr("HRIR multichannel spatializer")
                    Switch {
                        checked: c.surround === true
                        enabled: page.dspActive
                        Material.accent: theme.accent
                        onToggled: daemon.call("clavis.setDsp", { "surround": checked })
                    }
                }

                RogSliderRow {
                    label: qsTr("Bass Enhancement")
                    valueText: (c.bassAmount || 0) + "%"
                    from: 0; to: 100; stepSize: 5
                    value: c.bassAmount || 0
                    enabled: page.dspActive
                    onMoved: function(v) { daemon.call("clavis.setDsp", { "bassAmount": Math.round(v) }) }
                }

                RogSliderRow {
                    label: qsTr("Voice Clarity")
                    valueText: (c.voiceClarity || 0) + "%"
                    from: 0; to: 100; stepSize: 5
                    value: c.voiceClarity || 0
                    enabled: page.dspActive
                    onMoved: function(v) { daemon.call("clavis.setDsp", { "voiceClarity": Math.round(v) }) }
                }

                RogSettingRow {
                    label: qsTr("Room Reverb")
                    description: qsTr("Acoustic environment simulation")
                    RowLayout {
                        spacing: 10
                        ComboBox {
                            implicitWidth: 136
                            enabled: page.dspActive
                            model: [qsTr("Studio"), qsTr("Small Room"), qsTr("Theater"), qsTr("Hall"), qsTr("Arena")]
                            currentIndex: c.reverbRoom || 0
                            onActivated: daemon.call("clavis.setDsp", { "reverbRoom": currentIndex })
                        }
                        Switch {
                            checked: c.reverbEnabled === true
                            enabled: page.dspActive
                            Material.accent: theme.accent
                            onToggled: daemon.call("clavis.setDsp", { "reverbEnabled": checked })
                        }
                    }
                }

                RogSliderRow {
                    divider: false
                    label: qsTr("Pre-Amp Headroom")
                    valueText: (Number(c.preampDb || 0) >= 0 ? "+" : "") + Number(c.preampDb || 0).toFixed(1) + " dB"
                    from: -18.0; to: 6.0; stepSize: 0.5
                    value: Number(c.preampDb || 0)
                    enabled: page.dspActive
                    onMoved: function(v) { daemon.call("clavis.setDsp", { "preampDb": v }) }
                }
            }

            // Microphone & AI Noise Cancellation
            RogSection {
                title: qsTr("Microphone")

                RogSettingRow {
                    label: qsTr("Mute Microphone")
                    description: qsTr("Hardware ALSA capture switch on ROG Clavis")
                    Switch {
                        checked: c.micMuted === true
                        enabled: page.connected
                        Material.accent: theme.accent
                        onToggled: daemon.call("clavis.setMic", { "muted": checked })
                    }
                }

                RogSliderRow {
                    label: qsTr("Capture Gain")
                    valueText: (c.micVolume || 0) + "%"
                    from: 0; to: 100; stepSize: 5
                    value: c.micVolume || 80
                    enabled: page.connected
                    onMoved: function(v) { daemon.call("clavis.setMic", { "volume": Math.round(v) }) }
                }

                RogSettingRow {
                    divider: false
                    label: qsTr("AI Noise Cancellation")
                    description: qsTr("Onboard Clavis Intelligo DSP + PipeWire RNNoise")
                    RogSegmented {
                        enabled: page.connected
                        items: [
                            { label: qsTr("Off"), value: "off" },
                            { label: qsTr("Low"), value: "low" },
                            { label: qsTr("Medium"), value: "medium" },
                            { label: qsTr("High"), value: "high" }
                        ]
                        currentValue: c.micAncLevel || "off"
                        onSelected: function(v) { daemon.call("clavis.setMic", { "anc": v }) }
                    }
                }
            }

            // Clavis Aura RGB
            RogLightingPanel {
                title: qsTr("Clavis Logo LED")
                enabled: page.connected
                modes: ["static", "breathing", "cycle", "reactive", "off"]
                currentMode: (c.rgb && c.rgb.mode) ? c.rgb.mode : "static"
                currentColor: (c.rgb && c.rgb.color) ? c.rgb.color : "#FF0040"
                currentBrightness: (c.rgb && c.rgb.brightness !== undefined) ? c.rgb.brightness : 100
                applyText: qsTr("Apply Clavis RGB")
                onApplyRequested: function(zone, mode, color, brightness) {
                    daemon.call("clavis.setRgb", {
                        "mode": mode,
                        "color": color,
                        "brightness": brightness
                    })
                }
            }
        }
    }
}
