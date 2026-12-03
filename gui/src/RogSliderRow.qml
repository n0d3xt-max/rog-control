import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Item {
    id: root
    property string label: ""
    property string valueText: ""
    property real from: 0
    property real to: 100
    property real stepSize: 1
    property real value: 0
    property bool divider: true
    signal moved(real newValue)

    Layout.fillWidth: true
    implicitHeight: 48

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 16
        anchors.rightMargin: 16
        spacing: 14

        Label {
            text: root.label
            font.pixelSize: 13
            font.weight: Font.Medium
            color: theme.foreground
            Layout.preferredWidth: 145
            elide: Text.ElideRight
        }

        Slider {
            id: slider
            Layout.fillWidth: true
            from: root.from
            to: root.to
            stepSize: root.stepSize
            value: root.value
            enabled: root.enabled
            Material.accent: theme.accent
            onMoved: root.moved(value)
        }

        Label {
            text: root.valueText
            font.pixelSize: 12
            font.family: "monospace"
            font.weight: Font.Medium
            color: theme.accent
            Layout.preferredWidth: 74
            horizontalAlignment: Text.AlignRight
        }
    }

    Rectangle {
        visible: root.divider
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.leftMargin: 16
        anchors.rightMargin: 16
        height: 1
        color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.06)
    }
}
