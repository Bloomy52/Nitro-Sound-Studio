import QtQuick

// A stream's overview: the min/max of the decoded audio per column (`waveform`, float32 pairs) with the playhead.
// A stream can seek, so a click or drag on it jumps there while it plays.
Item {
    id: wave
    property var controller
    property var theme
    property var peaks: null
    readonly property string rollState: controller ? controller.rollState : "none"

    function unpack() {
        peaks = (controller && controller.rollState === "ready" && controller.kind === "stream")
            ? new Float32Array(controller.waveform) : null
        canvas.requestPaint()
    }
    Connections { target: wave.controller; function onRollChanged() { wave.unpack() } }
    Component.onCompleted: unpack()
    onWidthChanged: canvas.requestPaint()
    onHeightChanged: canvas.requestPaint()

    Canvas {
        id: canvas
        anchors.fill: parent
        onPaint: {
            const ctx = getContext("2d"), W = width, H = height, T = wave.theme
            ctx.fillStyle = T.base; ctx.fillRect(0, 0, W, H)
            const p = wave.peaks
            if (!p) return
            const columns = p.length / 2
            const mid = H / 2
            ctx.fillStyle = T.rowDark; ctx.fillRect(0, mid - 0.5, W, 1)
            ctx.fillStyle = T.cool
            for (let x = 0; x < W; ++x) {
                const c = Math.min(columns - 1, Math.floor(x / W * columns))
                const lo = p[2 * c], hi = p[2 * c + 1]
                ctx.fillRect(x, mid - hi * (mid - 6), 1, Math.max(1, (hi - lo) * (mid - 6)))
            }
        }
    }
    Rectangle {  // played part
        visible: wave.controller && wave.controller.active && wave.controller.duration > 0
        x: 0; width: parent.width * Math.min(1, wave.controller ? wave.controller.position / Math.max(0.001, wave.controller.duration) : 0)
        height: parent.height; color: "#46e0b0"; opacity: 0.12
    }
    Rectangle {  // playhead
        visible: wave.controller && wave.controller.active && wave.controller.duration > 0
        x: parent.width * Math.min(1, wave.controller ? wave.controller.position / Math.max(0.001, wave.controller.duration) : 0)
        width: 2; height: parent.height; color: wave.theme ? wave.theme.accent : "white"
    }
    MouseArea {
        anchors.fill: parent
        enabled: !!wave.controller && wave.controller.seekable
        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
        function jump(x) { wave.controller.seek(Math.max(0, Math.min(1, x / width)) * wave.controller.duration) }
        onPressed: function (m) { jump(m.x) }
        onPositionChanged: function (m) { if (pressed) jump(m.x) }
    }
    Text {
        anchors.centerIn: parent; color: wave.theme ? wave.theme.muted : "gray"; font.pixelSize: 13
        visible: wave.rollState !== "ready"
        text: wave.rollState === "building" ? qsTr("Decoding the stream…") : qsTr("The stream could not be decoded.")
    }
}
