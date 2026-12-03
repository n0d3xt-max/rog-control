import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: root
    property string text: ""
    property bool primary: false
    property bool active: false
    signal clicked()

    implicitWidth: Math.max(76, lbl.implicitWidth + 24)
    implicitHeight: 32
    radius: Math.max(Math.min(theme.radius, 6), 5)
    opacity: root.enabled ? 1.0 : 0.42

    color: {
        if (root.primary) {
            return mouse.pressed ? Qt.darker(theme.accent, 1.15)
                 : mouse.containsMouse ? Qt.lighter(theme.accent, 1.08)
                 : theme.accent
        }
        if (root.active) {
            return Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.16)
        }
        return mouse.pressed ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.12)
             : mouse.containsMouse ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08)
             : Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.04)
    }

    border.width: 1
    border.color: root.primary ? theme.accent
                : root.active ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.6)
                : Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.12)

    scale: (root.enabled && mouse.pressed) ? 0.97 : 1.0
    Behavior on scale { NumberAnimation { duration: 110; easing.type: Easing.OutCubic } }
    Behavior on color { ColorAnimation { duration: 120 } }

    Label {
        id: lbl
        anchors.centerIn: parent
        text: root.text
        font.pixelSize: 12
        font.weight: Font.DemiBold
        color: root.primary ? "#111217"
             : root.active ? theme.accent
             : theme.foreground
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        enabled: root.enabled
        hoverEnabled: true
        cursorShape: root.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
        onClicked: root.clicked()
    }
}
