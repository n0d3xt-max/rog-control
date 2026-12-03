import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root
    property string label: ""
    property string description: ""
    property bool divider: true
    default property alias control: controlSlot.data

    Layout.fillWidth: true
    implicitHeight: Math.max(48, rowLayout.implicitHeight + 20)

    RowLayout {
        id: rowLayout
        anchors.fill: parent
        anchors.leftMargin: 16
        anchors.rightMargin: 16
        anchors.topMargin: 10
        anchors.bottomMargin: 10
        spacing: 16

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2

            Label {
                text: root.label
                font.pixelSize: 13
                font.weight: Font.Medium
                color: theme.foreground
                elide: Text.ElideRight
                Layout.fillWidth: true
            }
            Label {
                text: root.description
                visible: root.description.length > 0
                font.pixelSize: 11
                color: theme.muted
                elide: Text.ElideRight
                Layout.fillWidth: true
            }
        }

        RowLayout {
            id: controlSlot
            spacing: 8
            Layout.alignment: Qt.AlignVCenter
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
