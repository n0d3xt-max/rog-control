import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Rectangle {
    id: overlay
    anchors.fill: parent
    color: "#CC000000"
    z: 100

    signal closed()

    MouseArea {
        anchors.fill: parent
        onClicked: overlay.closed()
    }

    Rectangle {
        width: 420
        height: col.implicitHeight + 40
        anchors.centerIn: parent
        color: theme.surface
        radius: theme.radius
        border.color: theme.accent
        border.width: 1

        ColumnLayout {
            id: col
            anchors.fill: parent
            anchors.margins: 20
            spacing: 10

            Label {
                text: qsTr("Keyboard Shortcuts")
                font.pixelSize: 16
                font.bold: true
                color: theme.accent
            }

            Repeater {
                model: [
                    { k: "1 / 2 / 3", d: qsTr("Switch between Clavis, Chakram X, and Zephyrus G14") },
                    { k: "B",         d: qsTr("Toggle Clavis Bit-Perfect / MQA Direct Bypass") },
                    { k: "M",         d: qsTr("Toggle Clavis Microphone Mute") },
                    { k: "R",         d: qsTr("Refresh all hardware telemetry") },
                    { k: "?",         d: qsTr("Toggle this shortcut overlay") },
                    { k: "Q",         d: qsTr("Quit ROG Control") }
                ]
                RowLayout {
                    Layout.fillWidth: true
                    Label {
                        text: modelData.k
                        font.bold: true
                        color: theme.accent
                        Layout.preferredWidth: 90
                    }
                    Label {
                        text: modelData.d
                        color: theme.foreground
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                    }
                }
            }
        }
    }
}
