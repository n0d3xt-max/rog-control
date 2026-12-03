import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root
    property string title: ""
    property string subtitle: ""
    default property alias content: bodyCol.data

    Layout.fillWidth: true
    spacing: 8

    RowLayout {
        Layout.fillWidth: true
        Layout.topMargin: 6
        visible: root.title.length > 0

        Label {
            text: root.title
            font.pixelSize: 13
            font.weight: Font.DemiBold
            color: theme.foreground
        }
        Label {
            text: root.subtitle
            visible: root.subtitle.length > 0
            font.pixelSize: 12
            color: theme.muted
            Layout.leftMargin: 6
        }
        Item { Layout.fillWidth: true }
    }

    Rectangle {
        Layout.fillWidth: true
        implicitHeight: bodyCol.implicitHeight
        radius: Math.max(theme.radius, 6)
        color: theme.surface
        border.width: 1
        border.color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.09)

        ColumnLayout {
            id: bodyCol
            anchors.left: parent.left
            anchors.right: parent.right
            spacing: 0
        }
    }
}
