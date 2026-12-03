import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

RogSection {
    id: root
    title: qsTr("Lighting")
    property bool showZoneSelector: false
    property var modes: ["static", "breathing", "cycle", "rainbow", "reactive", "off"]
    property string currentMode: "static"
    property string currentColor: "#FF0040"
    property int currentBrightness: 100
    property string applyText: qsTr("Apply Lighting")
    signal applyRequested(string zone, string mode, string color, int brightness)

    property string selectedZone: "all"
    property string selectedMode: currentMode
    property string selectedColor: currentColor
    property int selectedBrightness: currentBrightness
    property bool showApplied: false

    onCurrentModeChanged: selectedMode = currentMode
    onCurrentColorChanged: selectedColor = currentColor
    onCurrentBrightnessChanged: selectedBrightness = currentBrightness

    Timer {
        id: appliedTimer
        interval: 1600
        onTriggered: root.showApplied = false
    }

    RogSettingRow {
        visible: root.showZoneSelector
        label: qsTr("Zone")
        description: qsTr("Target a single LED zone or all three zones together")
        RogSegmented {
            enabled: root.enabled
            items: [
                { label: qsTr("All"), value: "all" },
                { label: qsTr("Logo"), value: "logo" },
                { label: qsTr("Scroll"), value: "scroll" },
                { label: qsTr("Underglow"), value: "underglow" }
            ]
            currentValue: root.selectedZone
            onSelected: function(v) { root.selectedZone = v }
        }
    }

    RogSettingRow {
        label: qsTr("Effect")
        description: qsTr("Hardware lighting animation mode")
        RogSegmented {
            enabled: root.enabled
            items: root.modes.map(function(m) {
                return { label: m.charAt(0).toUpperCase() + m.slice(1), value: m }
            })
            currentValue: root.selectedMode
            onSelected: function(v) { root.selectedMode = v }
        }
    }

    RogSettingRow {
        label: qsTr("Color")
        description: qsTr("Pick a swatch or enter a hex color")
        RowLayout {
            spacing: 8
            Repeater {
                model: ["#FF0040", "#FF6B00", "#FFD60A", "#22C55E", "#00FFD0", "#3B82F6", "#A855F7", "#FFFFFF"]
                Rectangle {
                    width: 22
                    height: 22
                    radius: 11
                    color: modelData
                    border.width: root.selectedColor.toUpperCase() === modelData ? 2 : 1
                    border.color: root.selectedColor.toUpperCase() === modelData ? theme.foreground : Qt.rgba(1, 1, 1, 0.18)
                    scale: swMouse.pressed ? 0.9 : 1.0
                    Behavior on scale { NumberAnimation { duration: 100 } }
                    MouseArea {
                        id: swMouse
                        anchors.fill: parent
                        enabled: root.enabled
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.selectedColor = modelData
                    }
                }
            }

            Rectangle {
                width: 88
                height: 30
                radius: 5
                color: Qt.rgba(theme.background.r, theme.background.g, theme.background.b, 0.75)
                border.width: 1
                border.color: hexInput.activeFocus ? theme.accent : Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.14)

                TextInput {
                    id: hexInput
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    verticalAlignment: TextInput.AlignVCenter
                    text: root.selectedColor
                    color: theme.foreground
                    font.pixelSize: 12
                    font.family: "monospace"
                    enabled: root.enabled
                    selectByMouse: true
                    onEditingFinished: {
                        if (/^#[0-9A-Fa-f]{6}$/.test(text.trim())) {
                            root.selectedColor = text.trim().toUpperCase()
                        } else {
                            text = root.selectedColor
                        }
                    }
                }
            }
        }
    }

    RogSliderRow {
        label: qsTr("Brightness")
        valueText: root.selectedBrightness + "%"
        from: 0; to: 100; stepSize: 5
        value: root.selectedBrightness
        enabled: root.enabled
        onMoved: function(v) { root.selectedBrightness = Math.round(v) }
    }

    RogSettingRow {
        divider: false
        label: root.showApplied ? qsTr("Lighting applied") : qsTr("Save to device")
        description: qsTr("Writes the selected effect, color, and brightness to hardware")
        RogButton {
            text: root.applyText
            primary: true
            enabled: root.enabled
            onClicked: {
                root.applyRequested(root.selectedZone, root.selectedMode, root.selectedColor, root.selectedBrightness)
                root.showApplied = true
                appliedTimer.restart()
            }
        }
    }
}
