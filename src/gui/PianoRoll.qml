import QtQuick

// The piano roll of the selected sequence or effect: pitch runs up, time runs right, and the playhead sweeps across
// while the view follows it. Notes come from the controller (`rollNotes`, one float32 sextuple per note) and the
// playhead from `rollPosition`, the time the audio device has taken, so what is lit is what is heard. A view only.
Item {
    id: roll
    property var controller
    property var theme
    property real viewSeconds: 8        // seconds across the note area (mouse wheel zooms)
    property real manualStart: 0        // left edge while nothing plays (drag to pan)
    property int hiddenParts: 0         // bit k: track k is hidden from the roll
    property int activeParts: 0         // bit k: track k has a note sounding now
    readonly property bool following: !!controller && controller.active
    readonly property string rollState: controller ? controller.rollState : "none"

    property var notes: null
    property int count: 0
    property bool hasDrums: false
    property real longest: 0
    property int keyLow: 48
    property int keyHigh: 72
    property bool dirty: true

    function hue(part) { return (part * 137.508 + 160) % 360 }
    function colorOf(part, velocity, lit) {
        const a = 0.5 + 0.5 * velocity / 127
        return "hsla(" + hue(part).toFixed(0) + "," + (lit ? 95 : 68) + "%," + (lit ? 74 : 58) + "%," + a.toFixed(2) + ")"
    }
    function isBlack(k) { const m = k % 12; return m === 1 || m === 3 || m === 6 || m === 8 || m === 10 }
    function noteName(k) { return ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"][k % 12] + (Math.floor(k / 12) - 1) }

    function unpack() {
        notes = null; count = 0; hasDrums = false; longest = 0
        if (controller && controller.rollState === "ready" && controller.kind !== "stream") {
            const f = new Float32Array(controller.rollNotes)
            for (let i = 0; i + 5 < f.length; i += 6) {
                longest = Math.max(longest, f[i + 1] - f[i])
                if (f[i + 5] > 0) hasDrums = true
            }
            notes = f; count = Math.floor(f.length / 6)
            let lo = controller.rollKeyLow - 2, hi = controller.rollKeyHigh + 2
            while (hi - lo < 23) { if (lo > 0) --lo; if (hi - lo < 23 && hi < 127) ++hi }
            keyLow = Math.max(0, lo); keyHigh = Math.min(127, hi)
        }
        hiddenParts = 0
        manualStart = 0
        dirty = true
    }
    Connections { target: roll.controller; function onRollChanged() { roll.unpack() } }
    Component.onCompleted: unpack()
    onWidthChanged: dirty = true
    onHeightChanged: dirty = true
    onViewSecondsChanged: dirty = true
    onHiddenPartsChanged: dirty = true
    onManualStartChanged: dirty = true

    function firstFrom(time) {
        let lo = 0, hi = count
        while (lo < hi) { const mid = (lo + hi) >> 1; if (notes[mid * 6] < time) lo = mid + 1; else hi = mid }
        return lo
    }

    Canvas {
        id: canvas
        anchors.fill: parent
        onPaint: roll.paintFrame(getContext("2d"), width, height)
    }

    FrameAnimation {
        running: roll.visible && !!roll.controller
        property real last: -1
        onTriggered: {
            const p = roll.controller.rollPosition
            if (roll.dirty || p !== last) { last = p; roll.dirty = false; canvas.requestPaint() }
        }
    }

    function paintFrame(ctx, W, H) {
        const T = theme
        ctx.fillStyle = T.base
        ctx.fillRect(0, 0, W, H)
        if (rollState !== "ready" || !notes) { activeParts = 0; return }

        const gutter = 52, ruler = 24, mini = 30
        const drumH = hasDrums ? 54 : 0
        const areaTop = ruler, areaBottom = H - mini - drumH - 6
        const areaH = areaBottom - areaTop, areaW = W - gutter
        const total = Math.max(controller.rollSeconds, 0.1)
        const span = Math.min(viewSeconds, Math.max(total, 1))
        const px = areaW / span
        const t = controller.rollPosition
        let start = following ? t - span * 0.2 : manualStart
        start = Math.max(0, Math.min(start, Math.max(0, total - span)))
        if (following && t > total - span * 0.8) start = Math.max(0, Math.min(t - span * 0.2, Math.max(0, total - span)))
        const end = start + span
        const rows = keyHigh - keyLow + 1
        const rowH = areaH / rows
        const xOf = function (time) { return gutter + (time - start) * px }
        const yOf = function (key) { return areaTop + (keyHigh - key) * rowH }

        // row stripes: black keys darker, C lines brighter
        for (let k = keyLow; k <= keyHigh; ++k) {
            ctx.fillStyle = isBlack(k) ? T.rowDark : T.rowLight
            ctx.fillRect(gutter, yOf(k), areaW, rowH)
            if (k % 12 === 0) { ctx.fillStyle = T.line; ctx.fillRect(gutter, yOf(k) + rowH - 1, areaW, 1) }
        }
        // time grid every second (or fewer when zoomed out)
        const step = span > 40 ? 10 : span > 16 ? 4 : span > 8 ? 2 : 1
        ctx.strokeStyle = T.grid; ctx.lineWidth = 1; ctx.fillStyle = T.muted
        ctx.font = "10px " + T.fontFamily
        ctx.beginPath()
        for (let s = Math.ceil(start / step) * step; s <= end; s += step) {
            const x = Math.round(xOf(s)) + 0.5
            ctx.moveTo(x, ruler); ctx.lineTo(x, areaBottom + drumH)
            ctx.fillText(Math.floor(s / 60) + ":" + ("0" + Math.floor(s % 60)).slice(-2), x + 3, 15)
        }
        ctx.stroke()
        ctx.fillStyle = T.panel
        ctx.fillRect(0, 0, gutter, H)
        ctx.fillStyle = T.base
        ctx.fillRect(gutter, 0, areaW, 1)

        // the loop: shaded region and its two edges
        const ls = controller.rollLoopStart, le = controller.rollLoopEnd
        if (ls >= 0 && le > ls) {
            const x0 = Math.max(gutter, xOf(ls)), x1 = Math.min(W, xOf(le))
            if (x1 > x0) {
                ctx.fillStyle = "rgba(255,200,87,0.07)"; ctx.fillRect(x0, ruler, x1 - x0, areaBottom + drumH - ruler)
                ctx.fillStyle = "rgba(255,200,87,0.9)"; ctx.fillRect(x0, 0, x1 - x0, 3)
            }
        }

        if (hasDrums) {
            ctx.fillStyle = T.rowDark; ctx.fillRect(gutter, areaBottom + 2, areaW, drumH - 2)
        }

        // notes
        const mask = hiddenParts
        const lit = {}
        let active = 0, drumLit = 0
        const drawNote = function (s, e, key, part, vel, drum, shift) {
            if ((mask >> part) & 1) return
            const xs = xOf(s + shift), xe = xOf(e + shift)
            if (xe < gutter || xs > W) return
            const now = s + shift <= t && t < e + shift
            const x = Math.max(gutter, xs), w = Math.max(3, Math.min(W, xe) - x)
            let y, h
            if (drum) {
                const row = (key % 24) / 24
                y = areaBottom + 4 + row * (drumH - 12); h = 4
            } else {
                if (key < keyLow || key > keyHigh) return
                y = yOf(key) + 1; h = Math.max(2, rowH - 2)
            }
            ctx.fillStyle = colorOf(part, vel, now)
            ctx.fillRect(x, y, w, h)
            if (now) {
                active |= 1 << part
                if (drum) ++drumLit; else lit[key] = part
                ctx.strokeStyle = "rgba(255,255,255,0.9)"; ctx.lineWidth = 1
                ctx.strokeRect(x + 0.5, y + 0.5, w - 1, h - 1)
            }
        }
        for (let i = firstFrom(start - longest); i < count; ++i) {
            const s = notes[i * 6]
            if (s > end) break
            drawNote(s, notes[i * 6 + 1], notes[i * 6 + 2], notes[i * 6 + 3], notes[i * 6 + 4], notes[i * 6 + 5] > 0, 0)
        }
        if (activeParts !== active) activeParts = active

        // drum lane
        if (hasDrums) {
            ctx.fillStyle = drumLit ? T.accent : T.muted
            ctx.font = "10px " + T.fontFamily
            ctx.fillText("DRUMS", 6, areaBottom + drumH / 2 + 4)
        }

        // key gutter (a vertical keyboard)
        for (let k = keyLow; k <= keyHigh; ++k) {
            const a = lit[k]
            const black = isBlack(k)
            ctx.fillStyle = a !== undefined ? colorOf(a, 127, true) : (black ? "#12171c" : "#d9e2ea")
            ctx.fillRect(0, yOf(k) + 0.5, black ? gutter * 0.62 : gutter - 1, Math.max(1, rowH - 1))
            if (k % 12 === 0 && rowH > 6) {
                ctx.fillStyle = "#1a232b"; ctx.font = "9px " + T.fontFamily
                ctx.fillText(noteName(k), gutter - 24, yOf(k) + rowH - 2)
            }
        }

        // playhead
        const hx = xOf(t)
        if (hx >= gutter && hx <= W) {
            ctx.fillStyle = T.accent; ctx.fillRect(hx - 1, ruler - 4, 2, areaBottom + drumH - ruler + 4)
            ctx.beginPath(); ctx.moveTo(hx - 5, ruler - 8); ctx.lineTo(hx + 5, ruler - 8); ctx.lineTo(hx, ruler - 1); ctx.fill()
        }

        // overview of the whole pass, with the window on it
        const my = H - mini
        ctx.fillStyle = T.panel; ctx.fillRect(gutter, my, areaW, mini - 2)
        const ox = function (time) { return gutter + time / total * areaW }
        const orow = (mini - 8) / rows
        for (let i = 0; i < count; ++i) {
            const part = notes[i * 6 + 3]
            if ((mask >> part) & 1) continue
            const key = notes[i * 6 + 2], drum = notes[i * 6 + 5] > 0
            if (!drum && (key < keyLow || key > keyHigh)) continue
            ctx.fillStyle = colorOf(part, 90, false)
            const y = drum ? my + mini - 7 : my + 3 + (keyHigh - key) * orow
            ctx.fillRect(ox(notes[i * 6]), y, Math.max(1, ox(notes[i * 6 + 1]) - ox(notes[i * 6])), Math.max(1, orow))
        }
        ctx.strokeStyle = T.accent; ctx.lineWidth = 1
        ctx.strokeRect(ox(start) + 0.5, my + 0.5, Math.max(4, ox(end) - ox(start)), mini - 3)
        ctx.fillStyle = T.accent; ctx.fillRect(ox(Math.min(t, total)) - 1, my, 2, mini - 2)

        ctx.fillStyle = T.muted; ctx.font = "10px " + T.fontFamily
        ctx.fillText(span.toFixed(1) + " s view · scroll to zoom" + (following ? "" : " · drag to pan"), gutter + 8, areaTop + 12)
        if (controller.loopPass > 1) ctx.fillText("loop pass " + controller.loopPass, W - 90, areaTop + 12)
    }

    MouseArea {
        anchors.fill: parent
        property real pressX: 0
        property real pressStart: 0
        onPressed: function (m) { pressX = m.x; pressStart = roll.manualStart }
        onPositionChanged: function (m) {
            if (roll.following || !roll.controller || roll.controller.rollSeconds <= 0) return
            const span = Math.min(roll.viewSeconds, Math.max(roll.controller.rollSeconds, 1))
            const pxPerSec = (roll.width - 52) / span
            roll.manualStart = Math.max(0, Math.min(pressStart - (m.x - pressX) / pxPerSec,
                                                   Math.max(0, roll.controller.rollSeconds - span)))
        }
        onWheel: function (w) {
            roll.viewSeconds = Math.max(2, Math.min(60, roll.viewSeconds * (w.angleDelta.y > 0 ? 0.88 : 1.14)))
        }
    }

    Text {
        anchors.centerIn: parent
        width: parent.width - 60
        horizontalAlignment: Text.AlignHCenter; wrapMode: Text.WordWrap
        color: roll.theme ? roll.theme.muted : "gray"; font.pixelSize: 13
        visible: roll.rollState !== "ready"
        text: roll.rollState === "building" ? qsTr("Reading the score…")
            : roll.rollState === "empty" ? qsTr("This sequence plays no notes of its own, so there is nothing to draw.")
            : roll.rollState === "failed" ? qsTr("The score could not be read.")
            : qsTr("Select a sequence or effect to see its notes.")
    }
}
