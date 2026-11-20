import QtQuick

// The piano roll of the selected sequence or effect: notes fall toward a keyboard along the bottom
// in the colour of their track. Notes come from the controller (`rollNotes`, one float32 sextuple per note) and the
// playhead from `rollPosition`, the time the audio device has taken, so what is lit is what is heard. A view only.
Item {
    id: roll
    property var controller
    property var theme
    property real viewSeconds: 1        // seconds of notes ahead of the keyboard (mouse wheel zooms)
    property real manualStart: 0        // time at the keyboard while nothing plays (drag to scroll)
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

    function roundRect(ctx, x, y, w, h, r) {
        r = Math.min(r, w / 2, h / 2)
        ctx.beginPath()
        ctx.moveTo(x + r, y); ctx.lineTo(x + w - r, y); ctx.quadraticCurveTo(x + w, y, x + w, y + r)
        ctx.lineTo(x + w, y + h - r); ctx.quadraticCurveTo(x + w, y + h, x + w - r, y + h)
        ctx.lineTo(x + r, y + h); ctx.quadraticCurveTo(x, y + h, x, y + h - r)
        ctx.lineTo(x, y + r); ctx.quadraticCurveTo(x, y, x + r, y); ctx.closePath()
    }
    function whitesBelow(k) { const o = Math.floor(k / 12), m = k % 12; return o * 7 + [0, 1, 1, 2, 2, 3, 4, 4, 5, 5, 6, 6][m] }

    // Notes fall toward a keyboard along the bottom (the way SpessaSynth draws them); the keys light in the colour of
    // the track that is sounding. When nothing plays, dragging scrolls through time.
    function paintFrame(ctx, W, H) {
        const T = theme
        ctx.fillStyle = "#0b0d12"
        ctx.fillRect(0, 0, W, H)
        if (rollState !== "ready" || !notes) { activeParts = 0; return }

        const total = Math.max(controller.rollSeconds, 0.1)
        const t = controller.rollPosition
        const now = following ? t : Math.max(0, Math.min(manualStart, total))
        let lo = keyLow, hi = keyHigh
        while (isBlack(lo)) --lo
        while (isBlack(hi)) ++hi
        const drumW = hasDrums ? Math.max(44, W * 0.07) : 0
        const keysW = W - drumW
        const firstWhite = whitesBelow(lo)
        const whites = whitesBelow(hi) - firstWhite + 1
        const ww = keysW / whites
        const keyH = Math.max(56, Math.min(120, H * 0.2))
        const keyTop = H - keyH
        const span = viewSeconds
        const pps = keyTop / span
        const xWhite = function (k) { return (whitesBelow(k) - firstWhite) * ww }
        const keyX = function (k) { return isBlack(k) ? xWhite(k) - ww * 0.3 : xWhite(k) }
        const keyW = function (k) { return isBlack(k) ? ww * 0.6 : ww }
        const yOf = function (time) { return keyTop - (time - now) * pps }
        const end = now + span

        // lanes: a faint column per white key, black-key columns a touch darker, brighter lines at each C
        for (let k = lo; k <= hi; ++k) {
            if (isBlack(k)) { ctx.fillStyle = "rgba(0,0,0,0.28)"; ctx.fillRect(keyX(k), 0, keyW(k), keyTop) }
            else if (k % 12 === 0 || k % 12 === 5) {
                ctx.fillStyle = k % 12 === 0 ? "rgba(255,255,255,0.10)" : "rgba(255,255,255,0.045)"
                ctx.fillRect(Math.round(xWhite(k)), 0, 1, keyTop)
            }
        }
        // beat lines
        const step = span > 20 ? 10 : span > 8 ? 4 : span > 4 ? 2 : span > 1.5 ? 1 : 0.5
        ctx.font = "10px " + T.fontFamily
        for (let s = Math.ceil(now / step) * step; s <= end; s += step) {
            const y = Math.round(yOf(s)) + 0.5
            ctx.fillStyle = "rgba(255,255,255,0.06)"; ctx.fillRect(0, y, keysW, 1)
            ctx.fillStyle = "rgba(255,255,255,0.28)"
            ctx.fillText(Math.floor(s / 60) + ":" + ("0" + Math.floor(s % 60)).slice(-2), 6, y - 3)
        }
        if (hasDrums) {
            ctx.fillStyle = "rgba(255,255,255,0.035)"; ctx.fillRect(keysW, 0, drumW, keyTop)
            ctx.fillStyle = "rgba(255,255,255,0.12)"; ctx.fillRect(keysW, 0, 1, H)
        }

        // the loop: a line at each edge and a tint between them
        const ls = controller.rollLoopStart, le = controller.rollLoopEnd
        if (ls >= 0 && le > ls) {
            const yTop = Math.max(0, yOf(le)), yBot = Math.min(keyTop, yOf(ls))
            if (yBot > yTop) { ctx.fillStyle = "rgba(255,200,87,0.06)"; ctx.fillRect(0, yTop, W, yBot - yTop) }
            ctx.fillStyle = "rgba(255,200,87,0.85)"
            ctx.font = "10px " + T.fontFamily
            if (ls >= now && ls <= end) { ctx.fillRect(0, yOf(ls) - 1, W, 2); ctx.fillText("LOOP START", W - 78, yOf(ls) - 5) }
            if (le >= now && le <= end) { ctx.fillRect(0, yOf(le) - 1, W, 2); ctx.fillText("LOOP END", W - 66, yOf(le) - 5) }
        }

        // falling notes
        const mask = hiddenParts
        const lit = {}
        let active = 0, drumLit = 0
        const drumLane = function (key) { return (key % 8) / 8 }
        const drawNote = function (s, e, key, part, vel, drum) {
            if ((mask >> part) & 1) return
            const yb = yOf(s), yt = yOf(e)
            if (yb < 0 || yt > keyTop) return
            const on = s <= now && now < e
            let x, w
            if (drum) { w = Math.max(6, drumW * 0.18); x = keysW + 6 + drumLane(key) * (drumW - 12 - w) }
            else {
                if (key < lo || key > hi) return
                x = keyX(key) + 1; w = keyW(key) - 2
            }
            const y0 = Math.max(-4, yt), y1 = Math.min(keyTop, yb)
            const h = Math.max(drum ? 4 : 3, y1 - y0 - 1)
            const hu = hue(part).toFixed(0)
            const a = (0.62 + 0.38 * vel / 127).toFixed(2)
            const g = ctx.createLinearGradient(x, 0, x + w, 0)
            g.addColorStop(0, "hsla(" + hu + ",85%," + (on ? 72 : 52) + "%," + a + ")")
            g.addColorStop(1, "hsla(" + hu + ",85%," + (on ? 60 : 40) + "%," + a + ")")
            ctx.fillStyle = g
            if (on) {
                // glow as a wider translucent copy; canvas shadows would stay on for everything drawn after
                ctx.fillStyle = "hsla(" + hu + ",100%,65%,0.22)"
                roundRect(ctx, x - 4, y1 - h - 4, w + 8, h + 8, Math.min(8, w / 2 + 4)); ctx.fill()
                ctx.fillStyle = g
            }
            roundRect(ctx, x, y1 - h, w, h, Math.min(5, w / 2))
            ctx.fill()
            ctx.strokeStyle = "hsla(" + hu + ",90%,80%," + (on ? "0.95" : "0.35") + ")"; ctx.lineWidth = 1
            ctx.stroke()
            if (on) { active |= 1 << part; if (drum) ++drumLit; else lit[key] = part }
        }
        for (let i = firstFrom(now - longest); i < count; ++i) {
            const s = notes[i * 6]
            if (s > end) break
            drawNote(s, notes[i * 6 + 1], notes[i * 6 + 2], notes[i * 6 + 3], notes[i * 6 + 4], notes[i * 6 + 5] > 0)
        }
        if (activeParts !== active) activeParts = active

        // keyboard: white keys first, then the black ones over them; sounding keys take the track's colour
        for (let k = lo; k <= hi; ++k) {
            if (isBlack(k)) continue
            const a = lit[k]
            const g = ctx.createLinearGradient(0, keyTop, 0, keyTop + keyH)
            if (a !== undefined) { g.addColorStop(0, "hsl(" + hue(a).toFixed(0) + ",85%,62%)"); g.addColorStop(1, "hsl(" + hue(a).toFixed(0) + ",85%,78%)") }
            else { g.addColorStop(0, "#f4f6f8"); g.addColorStop(1, "#c9cfd6") }
            ctx.fillStyle = g
            roundRect(ctx, xWhite(k) + 0.5, keyTop, ww - 1, keyH - 1, 3)
            ctx.fill()
            if (k % 12 === 0 && ww > 11) {
                ctx.fillStyle = a !== undefined ? "rgba(0,0,0,0.6)" : "#7a828b"; ctx.font = "9px " + T.fontFamily
                ctx.fillText(noteName(k), xWhite(k) + 3, keyTop + keyH - 6)
            }
        }
        for (let k = lo; k <= hi; ++k) {
            if (!isBlack(k)) continue
            const a = lit[k]
            const g = ctx.createLinearGradient(0, keyTop, 0, keyTop + keyH * 0.62)
            if (a !== undefined) { g.addColorStop(0, "hsl(" + hue(a).toFixed(0) + ",85%,45%)"); g.addColorStop(1, "hsl(" + hue(a).toFixed(0) + ",85%,58%)") }
            else { g.addColorStop(0, "#23272e"); g.addColorStop(1, "#0a0b0e") }
            ctx.fillStyle = g
            roundRect(ctx, keyX(k), keyTop, keyW(k), keyH * 0.62, 2)
            ctx.fill()
        }
        // the line the notes land on
        ctx.fillStyle = T.accent; ctx.fillRect(0, keyTop - 1, keysW, 2)
        if (hasDrums) {
            ctx.fillStyle = drumLit ? T.accent : "#1a1e26"; ctx.fillRect(keysW + 1, keyTop, drumW - 1, keyH - 1)
            ctx.fillStyle = drumLit ? "#0b0d12" : T.muted; ctx.font = "10px " + T.fontFamily
            ctx.fillText("DRUMS", keysW + 6, keyTop + keyH / 2 + 4)
        }

        ctx.fillStyle = "rgba(255,255,255,0.4)"; ctx.font = "10px " + T.fontFamily
        const hint = Math.round(span * 1000) + " ms ahead · scroll to zoom" + (following ? "" : " · drag to scroll")
        ctx.fillText(hint, keysW - 160, 14)
        if (controller.loopPass > 1) ctx.fillText("loop pass " + controller.loopPass, keysW - 160, 28)
    }

    MouseArea {
        anchors.fill: parent
        property real pressY: 0
        property real pressStart: 0
        onPressed: function (m) { pressY = m.y; pressStart = roll.manualStart }
        onPositionChanged: function (m) {
            if (roll.following || !roll.controller || roll.controller.rollSeconds <= 0) return
            const span = roll.viewSeconds
            const pxPerSec = Math.max(1, roll.height - 56) / span
            roll.manualStart = Math.max(0, Math.min(pressStart + (m.y - pressY) / pxPerSec, roll.controller.rollSeconds))
        }
        onWheel: function (w) {
            roll.viewSeconds = Math.max(0.25, Math.min(4, roll.viewSeconds * (w.angleDelta.y > 0 ? 0.88 : 1.14)))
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
