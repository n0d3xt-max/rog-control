import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: root
    property var items: []          // array of strings or { label, value, enabled }
    property var currentValue: ""
    signal selected(var value)

    implicitHeight: 32
    implicitWidth: row.implicitWidth + 6
    radius: Math.max(Math.min(theme.radius, 6), 5)
    color: Qt.rgba(theme.background.r, theme.background.g, theme.background.b, 0.7)
    border.width: 1
    border.color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.09)
    opacity: root.enabled ? 1.0 : 0.45

    Row {
        id: row
        anchors.centerIn: parent
        spacing: 2

        Repeater {
            model: root.items
            Rectangle {
                id: seg
                property string itemLabel: (typeof modelData === "object") ? modelData.label : String(modelData)
                property var itemVal: (typeof modelData === "object") ? modelData.value : modelData
                property bool itemEnabled: root.enabled && ((typeof modelData === "object" && modelData.enabled !== undefined) ? modelData.enabled : true)
                property bool isSelected: String(itemVal) === String(root.currentValue)

                height: 26
                width: Math.max(44, segLbl.implicitWidth + 18)
                radius: Math.max(Math.min(theme.radius, 5), 4)
                color: isSelected ? theme.accent
                     : (segMouse.containsMouse && itemEnabled) ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08)
                     : "transparent"
                opacity: itemEnabled ? 1.0 : 0.32

                Behavior on color { ColorAnimation { duration: 120 } }

                Label {
                    id: segLbl
                    anchors.centerIn: parent
                    text: seg.itemLabel
                    font.pixelSize: 12
                    font.weight: seg.isSelected ? Font.DemiBold : Font.Normal
                    color: seg.isSelected ? "#111217" : theme.foreground
                }

                MouseArea {
                    id: segMouse
                    anchors.fill: parent
                    enabled: seg.itemEnabled
                    hoverEnabled: true
                    cursorShape: seg.itemEnabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                    onClicked: root.selected(seg.itemVal)
                }
            }
        }
    }
}
