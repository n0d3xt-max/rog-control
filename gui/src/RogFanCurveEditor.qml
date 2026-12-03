import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

RogSection {
    id: root
    title: qsTr("Fan Curve Control")
    subtitle: qsTr("· Drag points along X (Temperature °C) and Y (Fan Speed %)")

    property bool available: false
    property string activeProfile: "balanced"
    property double cpuTempC: 0
    property double gpuTempC: 0
    property int cpuFanRpm: 0
    property int gpuFanRpm: 0
    property var fanCurves: ({})
    property string activeFanPreset: "balanced"
    property var customFanPresets: ({})
    property var fanCalibration: ({})

    signal applyCurve(string fan, bool enabled, var points)
    signal applyPreset(string name, string fan)
    signal savePreset(string name, string fan, var points)
    signal deletePreset(string name)
    signal calibrateRequested()
    signal resetCurves()

    property string selectedFan: "cpu" // "cpu" | "gpu"
    property bool curveEnabled: false
    property var points: [
        [30, 0], [45, 15], [55, 30], [65, 45],
        [75, 60], [85, 75], [92, 90], [98, 100]
    ]
    property int activeIdx: -1
    property bool dirty: false
    property bool showApplied: false

    readonly property bool isCalibrating: Boolean(fanCalibration && fanCalibration.calibrating === true)
    readonly property bool isCalibrated: Boolean(fanCalibration && fanCalibration.calibrated === true)
    readonly property int minRpm: selectedFan === "cpu"
        ? (fanCalibration && fanCalibration.cpuMinRpm !== undefined ? fanCalibration.cpuMinRpm : 0)
        : (fanCalibration && fanCalibration.gpuMinRpm !== undefined ? fanCalibration.gpuMinRpm : 0)
    readonly property int maxRpm: selectedFan === "cpu"
        ? (fanCalibration && fanCalibration.cpuMaxRpm !== undefined ? fanCalibration.cpuMaxRpm : 6500)
        : (fanCalibration && fanCalibration.gpuMaxRpm !== undefined ? fanCalibration.gpuMaxRpm : 6500)

    function estRpm(pct) {
        return Math.round(minRpm + (pct / 100.0) * (maxRpm - minRpm))
    }

    function customPresetNames() {
        if (!customFanPresets) return []
        return Object.keys(customFanPresets).sort()
    }

    function syncFromBackend() {
        if (!fanCurves || dirty) return
        var fc = fanCurves[selectedFan]
        if (!fc) return
        curveEnabled = fc.enabled === true
        if (fc.points && fc.points.length === 8) {
            var copy = []
            for (var i = 0; i < 8; ++i) {
                copy.push([Number(fc.points[i][0]), Number(fc.points[i][1])])
            }
            points = copy
            canvas.requestPaint()
        }
    }

    onFanCurvesChanged: syncFromBackend()
    onSelectedFanChanged: {
        dirty = false
        syncFromBackend()
        canvas.requestPaint()
    }
    onCpuTempCChanged: if (selectedFan === "cpu") canvas.requestPaint()
    onGpuTempCChanged: if (selectedFan === "gpu") canvas.requestPaint()

    Timer {
        id: appliedTimer
        interval: 1600
        onTriggered: root.showApplied = false
    }

    // 1. Default Built-In Presets (Quiet / Balanced / Aggressive)
    RogSettingRow {
        label: qsTr("Fan Preset")
        description: qsTr("Built-in default curves (not marked as custom)")
        RogSegmented {
            enabled: root.available && !root.isCalibrating
            items: [
                { label: qsTr("Quiet"), value: "quiet" },
                { label: qsTr("Balanced"), value: "balanced" },
                { label: qsTr("Aggressive"), value: "aggressive" }
            ]
            currentValue: root.activeFanPreset
            onSelected: function(v) {
                root.dirty = false
                root.applyPreset(v, "both")
            }
        }
    }

    // 2. Saved Custom Presets (if any) + Save New Custom Preset
    RogSettingRow {
        label: qsTr("Custom Presets")
        description: qsTr("Save the current curve under your own name or switch to a saved one")

        ColumnLayout {
            spacing: 8

            // Saved custom preset pills
            Flow {
                visible: root.customPresetNames().length > 0
                spacing: 6
                Layout.maximumWidth: 420

                Repeater {
                    model: root.customPresetNames()
                    Rectangle {
                        height: 28
                        width: pillRow.implicitWidth + 14
                        radius: 5
                        color: root.activeFanPreset === modelData
                            ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.2)
                            : Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.06)
                        border.width: 1
                        border.color: root.activeFanPreset === modelData
                            ? theme.accent
                            : Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.14)

                        RowLayout {
                            id: pillRow
                            anchors.centerIn: parent
                            spacing: 6

                            Label {
                                text: modelData
                                font.pixelSize: 12
                                font.weight: root.activeFanPreset === modelData ? Font.DemiBold : Font.Normal
                                color: root.activeFanPreset === modelData ? theme.accent : theme.foreground
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        root.dirty = false
                                        root.applyPreset(modelData, "both")
                                    }
                                }
                            }
                            Label {
                                text: "×"
                                font.pixelSize: 13
                                color: theme.muted
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.deletePreset(modelData)
                                }
                            }
                        }
                    }
                }
            }

            // Create & Save new named preset
            RowLayout {
                spacing: 8
                Rectangle {
                    width: 170
                    height: 32
                    radius: 5
                    color: Qt.rgba(theme.background.r, theme.background.g, theme.background.b, 0.75)
                    border.width: 1
                    border.color: presetNameInput.activeFocus ? theme.accent : Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.14)

                    TextInput {
                        id: presetNameInput
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        verticalAlignment: TextInput.AlignVCenter
                        color: theme.foreground
                        font.pixelSize: 12
                        selectByMouse: true
                        enabled: root.available && !root.isCalibrating

                        Label {
                            anchors.fill: parent
                            verticalAlignment: Text.AlignVCenter
                            text: qsTr("Custom preset name...")
                            color: theme.muted
                            font.pixelSize: 12
                            visible: presetNameInput.text.length === 0
                        }
                    }
                }

                RogButton {
                    text: qsTr("Save Preset")
                    enabled: root.available && !root.isCalibrating && presetNameInput.text.trim().length > 0
                    onClicked: {
                        var nm = presetNameInput.text.trim()
                        root.dirty = false
                        root.savePreset(nm, "both", root.points)
                        presetNameInput.text = ""
                        root.showApplied = true
                        appliedTimer.restart()
                    }
                }
            }
        }
    }

    // 3. Fan Calibration Row (0% min RPM & 100% max RPM)
    RogSettingRow {
        label: qsTr("Fan Calibration (0% – 100% RPM)")
        description: root.isCalibrating
            ? (root.fanCalibration.status || qsTr("Calibrating fans (~10s)..."))
            : root.isCalibrated
            ? qsTr("CPU: %1–%2 RPM  ·  GPU: %3–%4 RPM")
                  .arg(root.fanCalibration.cpuMinRpm || 0)
                  .arg(root.fanCalibration.cpuMaxRpm || 6500)
                  .arg(root.fanCalibration.gpuMinRpm || 0)
                  .arg(root.fanCalibration.gpuMaxRpm || 6500)
            : qsTr("Not calibrated yet — spins fans to 0% and 100% (~10s) to measure real RPM limits")

        RogButton {
            text: root.isCalibrating ? qsTr("Calibrating...") : qsTr("Calibrate Fans")
            enabled: root.available && !root.isCalibrating
            onClicked: root.calibrateRequested()
        }
    }

    // 4. Fan Selector + Live Readout
    RogSettingRow {
        label: root.selectedFan === "cpu"
            ? qsTr("CPU Fan  (%1 °C · %2 RPM)").arg(root.cpuTempC.toFixed(1)).arg(root.cpuFanRpm)
            : qsTr("GPU Fan  (%1 °C · %2 RPM)").arg(root.gpuTempC.toFixed(1)).arg(root.gpuFanRpm)
        description: qsTr("Active preset: %1  ·  Profile: %2").arg(root.activeFanPreset).arg(root.activeProfile)

        RogSegmented {
            enabled: root.available && !root.isCalibrating
            items: [
                { label: qsTr("CPU Fan"), value: "cpu" },
                { label: qsTr("GPU Fan"), value: "gpu" }
            ]
            currentValue: root.selectedFan
            onSelected: function(v) { root.selectedFan = v }
        }
    }

    // 5. Interactive X/Y Curve Graph
    Item {
        id: graphWrap
        Layout.fillWidth: true
        implicitHeight: 276

        readonly property real padL: 52
        readonly property real padR: 22
        readonly property real padT: 20
        readonly property real padB: 36
        readonly property real plotW: Math.max(100, width - padL - padR)
        readonly property real plotH: Math.max(100, height - padT - padB)
        readonly property real minTemp: 20
        readonly property real maxTemp: 100

        function tempToX(t) {
            return padL + ((t - minTemp) / (maxTemp - minTemp)) * plotW
        }
        function speedToY(s) {
            return padT + (1.0 - (s / 100.0)) * plotH
        }
        function xToTemp(x) {
            var frac = (x - padL) / plotW
            return Math.round(minTemp + Math.max(0, Math.min(1, frac)) * (maxTemp - minTemp))
        }
        function yToSpeed(y) {
            var frac = 1.0 - ((y - padT) / plotH)
            return Math.round(Math.max(0, Math.min(1, frac)) * 100)
        }

        Canvas {
            id: canvas
            anchors.fill: parent
            onWidthChanged: requestPaint()
            onHeightChanged: requestPaint()

            onPaint: {
                var ctx = getContext("2d")
                ctx.reset()
                ctx.clearRect(0, 0, width, height)

                var padL = graphWrap.padL
                var padT = graphWrap.padT
                var plotW = graphWrap.plotW
                var plotH = graphWrap.plotH

                ctx.fillStyle = Qt.rgba(theme.background.r, theme.background.g, theme.background.b, 0.55)
                ctx.fillRect(padL, padT, plotW, plotH)

                // Horizontal Y grid lines (0%, 20%, 40%, 60%, 80%, 100%)
                ctx.font = "11px monospace"
                ctx.textBaseline = "middle"
                for (var s = 0; s <= 100; s += 20) {
                    var gy = graphWrap.speedToY(s)
                    ctx.strokeStyle = Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, s === 0 ? 0.18 : 0.08)
                    ctx.lineWidth = 1
                    ctx.beginPath()
                    ctx.moveTo(padL, gy)
                    ctx.lineTo(padL + plotW, gy)
                    ctx.stroke()

                    ctx.fillStyle = theme.muted
                    ctx.textAlign = "right"
                    ctx.fillText(s + "%", padL - 8, gy)
                }

                // Vertical X grid lines (20°C .. 100°C every 10°C)
                ctx.textBaseline = "top"
                ctx.textAlign = "center"
                for (var t = 20; t <= 100; t += 10) {
                    var gx = graphWrap.tempToX(t)
                    ctx.strokeStyle = Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, t === 20 ? 0.18 : 0.08)
                    ctx.lineWidth = 1
                    ctx.beginPath()
                    ctx.moveTo(gx, padT)
                    ctx.lineTo(gx, padT + plotH)
                    ctx.stroke()

                    ctx.fillStyle = theme.muted
                    ctx.fillText(t + "°C", gx, padT + plotH + 8)
                }

                // Live Temperature vertical indicator line
                var liveT = root.selectedFan === "cpu" ? root.cpuTempC : root.gpuTempC
                if (liveT >= 20 && liveT <= 100) {
                    var lx = graphWrap.tempToX(liveT)
                    ctx.strokeStyle = Qt.rgba(0.29, 0.87, 0.50, 0.55)
                    ctx.lineWidth = 1.5
                    ctx.setLineDash([4, 4])
                    ctx.beginPath()
                    ctx.moveTo(lx, padT)
                    ctx.lineTo(lx, padT + plotH)
                    ctx.stroke()
                    ctx.setLineDash([])
                }

                // Curve area fill & polyline
                if (root.points.length === 8) {
                    ctx.beginPath()
                    ctx.moveTo(graphWrap.tempToX(root.points[0][0]), padT + plotH)
                    for (var i = 0; i < 8; ++i) {
                        ctx.lineTo(graphWrap.tempToX(root.points[i][0]), graphWrap.speedToY(root.points[i][1]))
                    }
                    ctx.lineTo(graphWrap.tempToX(root.points[7][0]), padT + plotH)
                    ctx.closePath()
                    ctx.fillStyle = Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.16)
                    ctx.fill()

                    ctx.beginPath()
                    for (var j = 0; j < 8; ++j) {
                        var px = graphWrap.tempToX(root.points[j][0])
                        var py = graphWrap.speedToY(root.points[j][1])
                        if (j === 0) ctx.moveTo(px, py)
                        else ctx.lineTo(px, py)
                    }
                    ctx.strokeStyle = theme.accent
                    ctx.lineWidth = 2.2
                    ctx.stroke()
                }
            }
        }

        // 8 Draggable Control Point Handles
        Repeater {
            model: 8
            Item {
                id: handle
                property int ptTemp: root.points[index] ? root.points[index][0] : 50
                property int ptSpeed: root.points[index] ? root.points[index][1] : 50

                x: graphWrap.tempToX(ptTemp) - width / 2
                y: graphWrap.speedToY(ptSpeed) - height / 2
                width: 24
                height: 24
                z: (root.activeIdx === index || ptMouse.containsMouse) ? 10 : 2

                Rectangle {
                    anchors.centerIn: parent
                    width: (root.activeIdx === index || ptMouse.containsMouse) ? 14 : 11
                    height: width
                    radius: width / 2
                    color: theme.accent
                    border.width: 2
                    border.color: theme.background
                    Behavior on width { NumberAnimation { duration: 90 } }
                }

                // Floating coordinate + calibrated RPM badge on hover/drag
                Rectangle {
                    visible: root.activeIdx === index || ptMouse.containsMouse
                    anchors.bottom: parent.top
                    anchors.bottomMargin: 4
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: badgeLbl.implicitWidth + 12
                    height: 22
                    radius: 4
                    color: theme.background
                    border.width: 1
                    border.color: theme.accent

                    Label {
                        id: badgeLbl
                        anchors.centerIn: parent
                        text: root.isCalibrated
                            ? (handle.ptTemp + "°C · " + handle.ptSpeed + "% (~" + root.estRpm(handle.ptSpeed) + " RPM)")
                            : (handle.ptTemp + "°C · " + handle.ptSpeed + "%")
                        font.pixelSize: 11
                        font.family: "monospace"
                        color: theme.foreground
                    }
                }

                MouseArea {
                    id: ptMouse
                    anchors.fill: parent
                    enabled: root.available && !root.isCalibrating
                    hoverEnabled: true
                    preventStealing: true
                    cursorShape: Qt.PointingHandCursor

                    onPressed: root.activeIdx = index
                    onReleased: root.activeIdx = -1
                    onPositionChanged: function(mouse) {
                        if (!pressed) return
                        var pos = mapToItem(graphWrap, mouse.x, mouse.y)
                        var newT = graphWrap.xToTemp(pos.x)
                        var newS = graphWrap.yToSpeed(pos.y)

                        var minAllowed = (index > 0) ? (root.points[index - 1][0] + 1) : 20
                        var maxAllowed = (index < 7) ? (root.points[index + 1][0] - 1) : 100
                        newT = Math.max(minAllowed, Math.min(maxAllowed, newT))

                        var next = root.points.slice()
                        next[index] = [newT, newS]
                        root.points = next
                        root.curveEnabled = true
                        root.dirty = true
                        canvas.requestPaint()
                    }
                }
            }
        }
    }

    // 6. Bottom action bar: Reset Default + Apply Curve
    RogSettingRow {
        divider: false
        label: root.showApplied ? qsTr("Fan curve applied") : qsTr("Apply Changes")
        description: qsTr("Applies edited curve points directly to %1 fan").arg(root.selectedFan.toUpperCase())

        RowLayout {
            spacing: 8

            RogButton {
                text: qsTr("Reset Default")
                enabled: root.available && !root.isCalibrating
                onClicked: {
                    root.dirty = false
                    root.resetCurves()
                }
            }
            RogButton {
                text: qsTr("Apply Curve")
                primary: true
                enabled: root.available && !root.isCalibrating
                onClicked: {
                    root.dirty = false
                    root.applyCurve(root.selectedFan, true, root.points)
                    root.showApplied = true
                    appliedTimer.restart()
                }
            }
        }
    }
}
