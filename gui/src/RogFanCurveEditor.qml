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

    signal applyCurve(string fan, bool enabled, var points)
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

    // Top control row: Fan selector + Live readout + Enable toggle
    RogSettingRow {
        label: root.selectedFan === "cpu"
            ? qsTr("CPU Fan  (%1 °C · %2 RPM)").arg(root.cpuTempC.toFixed(1)).arg(root.cpuFanRpm)
            : qsTr("GPU Fan  (%1 °C · %2 RPM)").arg(root.gpuTempC.toFixed(1)).arg(root.gpuFanRpm)
        description: qsTr("Editing %1 profile curve").arg(root.activeProfile)

        RowLayout {
            spacing: 12
            RogSegmented {
                enabled: root.available
                items: [
                    { label: qsTr("CPU Fan"), value: "cpu" },
                    { label: qsTr("GPU Fan"), value: "gpu" }
                ]
                currentValue: root.selectedFan
                onSelected: function(v) { root.selectedFan = v }
            }
            Switch {
                text: qsTr("Custom")
                checked: root.curveEnabled
                enabled: root.available
                Material.accent: theme.accent
                onToggled: {
                    root.curveEnabled = checked
                    root.dirty = true
                }
            }
        }
    }

    // Interactive X/Y Curve Graph
    Item {
        id: graphWrap
        Layout.fillWidth: true
        implicitHeight: 276

        readonly property real padL: 48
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

                // Plot background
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

                // Curve area fill
                if (root.points.length === 8) {
                    ctx.beginPath()
                    ctx.moveTo(graphWrap.tempToX(root.points[0][0]), padT + plotH)
                    for (var i = 0; i < 8; ++i) {
                        ctx.lineTo(graphWrap.tempToX(root.points[i][0]), graphWrap.speedToY(root.points[i][1]))
                    }
                    ctx.lineTo(graphWrap.tempToX(root.points[7][0]), padT + plotH)
                    ctx.closePath()
                    ctx.fillStyle = Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, root.curveEnabled ? 0.16 : 0.07)
                    ctx.fill()

                    // Curve polyline
                    ctx.beginPath()
                    for (var j = 0; j < 8; ++j) {
                        var px = graphWrap.tempToX(root.points[j][0])
                        var py = graphWrap.speedToY(root.points[j][1])
                        if (j === 0) ctx.moveTo(px, py)
                        else ctx.lineTo(px, py)
                    }
                    ctx.strokeStyle = root.curveEnabled ? theme.accent : theme.muted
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
                    color: root.curveEnabled ? theme.accent : theme.muted
                    border.width: 2
                    border.color: theme.background
                    Behavior on width { NumberAnimation { duration: 90 } }
                }

                // Floating coordinate badge on hover/drag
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
                        text: handle.ptTemp + "°C · " + handle.ptSpeed + "%"
                        font.pixelSize: 11
                        font.family: "monospace"
                        color: theme.foreground
                    }
                }

                MouseArea {
                    id: ptMouse
                    anchors.fill: parent
                    enabled: root.available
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

                        // Keep X temperatures strictly monotonic across the 8 points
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

    // Bottom action bar: Quick presets + Reset + Apply
    RogSettingRow {
        divider: false
        label: root.showApplied ? qsTr("Fan curve applied") : qsTr("Presets & Apply")
        description: qsTr("Writes the 8-point curve to asusd for the active profile")

        RowLayout {
            spacing: 8

            RogButton {
                text: qsTr("Quiet")
                enabled: root.available
                onClicked: {
                    root.points = [[30,0],[45,10],[55,20],[65,30],[75,45],[85,60],[92,75],[98,90]]
                    root.curveEnabled = true
                    root.dirty = true
                    canvas.requestPaint()
                }
            }
            RogButton {
                text: qsTr("Balanced")
                enabled: root.available
                onClicked: {
                    root.points = [[30,0],[45,15],[55,30],[65,45],[75,60],[85,75],[92,90],[98,100]]
                    root.curveEnabled = true
                    root.dirty = true
                    canvas.requestPaint()
                }
            }
            RogButton {
                text: qsTr("Aggressive")
                enabled: root.available
                onClicked: {
                    root.points = [[30,20],[42,35],[52,50],[62,65],[72,80],[82,92],[90,100],[98,100]]
                    root.curveEnabled = true
                    root.dirty = true
                    canvas.requestPaint()
                }
            }
            RogButton {
                text: qsTr("Reset Default")
                enabled: root.available
                onClicked: {
                    root.dirty = false
                    root.resetCurves()
                }
            }
            RogButton {
                text: qsTr("Apply Curve")
                primary: true
                enabled: root.available
                onClicked: {
                    root.dirty = false
                    root.applyCurve(root.selectedFan, root.curveEnabled, root.points)
                    root.showApplied = true
                    appliedTimer.restart()
                }
            }
        }
    }
}
