import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: root
    width: 1160
    height: 780
    minimumWidth: 920
    minimumHeight: 640
    visible: true
    title: qsTr("ROG Control")
    color: theme.background

    Material.theme: Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground
    Material.roundedScale: theme.radius

    property int activeTab: 0
    property bool showShortcuts: false

    Shortcut { sequence: "Q"; context: Qt.ApplicationShortcut; onActivated: Qt.quit() }
    Shortcut { sequence: "?"; context: Qt.ApplicationShortcut; onActivated: root.showShortcuts = !root.showShortcuts }
    Shortcut { sequence: "Escape"; context: Qt.ApplicationShortcut; onActivated: root.showShortcuts = false }
    Shortcut { sequence: "1"; context: Qt.ApplicationShortcut; onActivated: root.activeTab = 0 }
    Shortcut { sequence: "2"; context: Qt.ApplicationShortcut; onActivated: root.activeTab = 1 }
    Shortcut { sequence: "3"; context: Qt.ApplicationShortcut; onActivated: root.activeTab = 2 }
    Shortcut { sequence: "4"; context: Qt.ApplicationShortcut; onActivated: root.activeTab = 3 }
    Shortcut { sequence: "B"; context: Qt.ApplicationShortcut; onActivated: daemon.call("clavis.setBypass", {}) }
    Shortcut { sequence: "M"; context: Qt.ApplicationShortcut; onActivated: daemon.call("clavis.setMic", { "muted": !(daemon.clavis.micMuted === true) }) }
    Shortcut { sequence: "R"; context: Qt.ApplicationShortcut; onActivated: daemon.refreshAll() }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        // Restrained Navigation Sidebar
        Rectangle {
            Layout.preferredWidth: 228
            Layout.fillHeight: true
            color: theme.surface

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 14
                spacing: 4

                // App Header
                RowLayout {
                    Layout.fillWidth: true
                    Layout.leftMargin: 6
                    Layout.topMargin: 6
                    Layout.bottomMargin: 12
                    spacing: 10

                    Rectangle {
                        width: 28; height: 28; radius: 6
                        color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.16)
                        border.width: 1
                        border.color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.4)
                        Label {
                            anchors.centerIn: parent
                            text: "R"
                            font.pixelSize: 14
                            font.bold: true
                            color: theme.accent
                        }
                    }

                    ColumnLayout {
                        spacing: 1
                        Label {
                            text: qsTr("ROG Control")
                            font.pixelSize: 14
                            font.weight: Font.DemiBold
                            color: theme.foreground
                        }
                        Label {
                            text: daemon.daemonConnected ? qsTr("Daemon active") : qsTr("Daemon offline")
                            font.pixelSize: 11
                            color: daemon.daemonConnected ? "#4ADE80" : "#F87171"
                        }
                    }
                }

                Label {
                    text: qsTr("Devices")
                    font.pixelSize: 11
                    font.weight: Font.Medium
                    color: theme.muted
                    Layout.leftMargin: 8
                    Layout.bottomMargin: 4
                }

                Repeater {
                    model: [
                        {
                            idx: 0,
                            title: qsTr("ROG Clavis"),
                            sub: daemon.clavis.connected === true
                                ? ((daemon.clavis.bitDepth || 32) + "-bit · " + Math.round((daemon.clavis.sampleRate || 48000) / 1000) + " kHz")
                                : qsTr("Disconnected"),
                            on: daemon.clavis.connected === true
                        },
                        {
                            idx: 1,
                            title: qsTr("ROG Chakram X"),
                            sub: daemon.chakram.connected === true
                                ? ((daemon.chakram.transport || "rf24").toUpperCase() + " · " + (daemon.chakram.batteryPct || 0) + "%")
                                : qsTr("Disconnected"),
                            on: daemon.chakram.connected === true
                        },
                        {
                            idx: 2,
                            title: qsTr("Zephyrus G14"),
                            sub: daemon.laptop.connected === true
                                ? (Math.round(daemon.laptop.cpuTempC || 0) + "°C · " + (daemon.laptop.profile || "balanced"))
                                : qsTr("Unavailable"),
                            on: daemon.laptop.connected === true
                        }
                    ]

                    Rectangle {
                        id: navItem
                        Layout.fillWidth: true
                        height: 50
                        radius: Math.max(Math.min(theme.radius, 6), 5)
                        color: root.activeTab === modelData.idx
                             ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08)
                             : navMouse.containsMouse
                             ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.04)
                             : "transparent"

                        Behavior on color { ColorAnimation { duration: 120 } }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            spacing: 10

                            Rectangle {
                                width: 7; height: 7; radius: 4
                                color: modelData.on ? "#4ADE80" : Qt.rgba(theme.muted.r, theme.muted.g, theme.muted.b, 0.45)
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 1
                                Label {
                                    text: modelData.title
                                    font.pixelSize: 13
                                    font.weight: root.activeTab === modelData.idx ? Font.DemiBold : Font.Medium
                                    color: root.activeTab === modelData.idx ? theme.foreground : Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.82)
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }
                                Label {
                                    text: modelData.sub
                                    font.pixelSize: 11
                                    color: theme.muted
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }
                            }
                        }

                        MouseArea {
                            id: navMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.activeTab = modelData.idx
                        }
                    }
                }

                Label {
                    text: qsTr("Ecosystem")
                    font.pixelSize: 11
                    font.weight: Font.Medium
                    color: theme.muted
                    Layout.leftMargin: 8
                    Layout.topMargin: 14
                    Layout.bottomMargin: 4
                }

                Rectangle {
                    Layout.fillWidth: true
                    height: 44
                    radius: Math.max(Math.min(theme.radius, 6), 5)
                    color: root.activeTab === 3
                         ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08)
                         : auraNavMouse.containsMouse
                         ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.04)
                         : "transparent"

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        spacing: 10

                        Rectangle {
                            width: 10; height: 10; radius: 5
                            color: daemon.aura.color || theme.accent
                            border.width: 1
                            border.color: Qt.rgba(1, 1, 1, 0.25)
                        }

                        Label {
                            text: qsTr("Aura Sync")
                            font.pixelSize: 13
                            font.weight: root.activeTab === 3 ? Font.DemiBold : Font.Medium
                            color: theme.foreground
                            Layout.fillWidth: true
                        }

                        Label {
                            text: daemon.aura.synced === true ? qsTr("On") : qsTr("Off")
                            font.pixelSize: 11
                            color: daemon.aura.synced === true ? theme.accent : theme.muted
                        }
                    }

                    MouseArea {
                        id: auraNavMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.activeTab = 3
                    }
                }

                Item { Layout.fillHeight: true }

                Rectangle {
                    Layout.fillWidth: true
                    height: 1
                    color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.07)
                }

                RowLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 6
                    Layout.leftMargin: 4
                    Layout.rightMargin: 4
                    RogButton {
                        Layout.fillWidth: true
                        text: qsTr("Shortcuts (?)")
                        onClicked: root.showShortcuts = true
                    }
                }
            }

            // Right 1px hairline divider
            Rectangle {
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                anchors.right: parent.right
                width: 1
                color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08)
            }
        }

        // Main Content Column
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            // Daemon error banner
            Rectangle {
                Layout.fillWidth: true
                height: daemon.daemonError.length > 0 ? 40 : 0
                visible: daemon.daemonError.length > 0
                color: "#3F171A"

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 20
                    anchors.rightMargin: 20
                    Label {
                        text: daemon.daemonError
                        color: "#FECACA"
                        font.pixelSize: 12
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                    }
                    RogButton {
                        text: qsTr("Reconnect")
                        onClicked: daemon.reconnect()
                    }
                }
            }

            StackLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: root.activeTab

                ClavisPage { }
                ChakramXPage { }
                ZephyrusPage { }
                AuraSyncPage { }
            }
        }
    }

    ShortcutOverlay {
        visible: root.showShortcuts
        onClosed: root.showShortcuts = false
    }
}
