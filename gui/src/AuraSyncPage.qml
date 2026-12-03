import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Flickable {
    id: page
    contentWidth: width
    contentHeight: outer.implicitHeight + 48
    clip: true

    property var a: daemon.aura || ({})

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
                spacing: 4
                Label {
                    text: qsTr("Aura Sync")
                    font.pixelSize: 22
                    font.weight: Font.DemiBold
                    color: theme.foreground
                }
                Label {
                    text: qsTr("Synchronize lighting across all connected ASUS ROG devices")
                    font.pixelSize: 13
                    color: theme.muted
                }
            }

            RogSection {
                title: qsTr("Sync State")

                RogSettingRow {
                    label: qsTr("Cross-device synchronization")
                    description: qsTr("Automatically apply Aura Sync changes to newly plugged-in devices")
                    Switch {
                        checked: a.synced === true
                        Material.accent: theme.accent
                        onToggled: daemon.call("aura.set", { "synced": checked })
                    }
                }

                RogSettingRow {
                    divider: false
                    label: qsTr("Connected targets")
                    description: qsTr("Devices that will receive Aura Sync broadcasts")
                    RowLayout {
                        spacing: 8
                        Repeater {
                            model: [
                                { name: qsTr("ROG Clavis"), on: daemon.clavis.connected === true },
                                { name: qsTr("ROG Chakram X"), on: daemon.chakram.connected === true }
                            ]
                            Rectangle {
                                height: 26
                                width: chipRow.implicitWidth + 16
                                radius: 13
                                color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.06)
                                border.width: 1
                                border.color: modelData.on ? Qt.rgba(0.4, 0.73, 0.42, 0.5) : Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.1)
                                RowLayout {
                                    id: chipRow
                                    anchors.centerIn: parent
                                    spacing: 6
                                    Rectangle {
                                        width: 6; height: 6; radius: 3
                                        color: modelData.on ? "#4ADE80" : theme.muted
                                    }
                                    Label {
                                        text: modelData.name
                                        font.pixelSize: 11
                                        color: modelData.on ? theme.foreground : theme.muted
                                    }
                                }
                            }
                        }
                    }
                }
            }

            RogLightingPanel {
                title: qsTr("Unified Lighting")
                currentMode: a.mode || "static"
                currentColor: a.color || "#FF0040"
                currentBrightness: a.brightness !== undefined ? a.brightness : 100
                applyText: qsTr("Apply to All Devices")
                onApplyRequested: function(zone, mode, color, brightness) {
                    daemon.call("aura.set", {
                        "synced": true,
                        "apply": true,
                        "mode": mode,
                        "color": color,
                        "brightness": brightness
                    })
                }
            }
        }
    }
}
