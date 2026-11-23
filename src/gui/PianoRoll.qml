import QtQuick

// The piano roll of the selected sequence or effect: notes fall toward a keyboard along the bottom
// in the colour of their track. Notes come from the controller (`rollNotes`, one float32 sextuple per note) and the
// playhead from `rollPosition`, the time the audio device has taken, so what is lit is what is heard.
// Two PianoRollViews draw the picture on the GPU, the lanes under the notes and keys; the text labels are ordinary
// Text items placed between and over them, by baseline, where the Canvas this replaced drew them. A view only.
Item {
    id: roll
    clip: true
    property var controller
    property var theme
    property real viewSeconds: 1        // seconds of notes ahead of the keyboard (mouse wheel zooms)
    property real manualStart: 0        // time at the keyboard while nothing plays (drag to scroll)
    property int hiddenParts: 0         // bit k: track k is hidden from the roll
    readonly property int activeParts: view.activeParts   // bit k: track k has a note sounding now
    readonly property bool following: !!controller && controller.active
    readonly property string rollState: controller ? controller.rollState : "none"
    readonly property bool ready: rollState === "ready" && !!controller && controller.kind !== "stream"

    property real shown: 0              // the playhead, carried forward between the controller's updates
    readonly property real now: following ? shown : Math.max(0, Math.min(manualStart, controller ? controller.rollSeconds : 0))

    function unpack() {
        if (ready) {
            lanes.noteData = view.noteData = controller.rollNotes
            const onKeys = controller.drumsOnPiano
            let lo = (onKeys ? controller.rollAllKeyLow : controller.rollKeyLow) - 2
            let hi = (onKeys ? controller.rollAllKeyHigh : controller.rollKeyHigh) + 2
            while (hi - lo < 23) { if (lo > 0) --lo; if (hi - lo < 23 && hi < 127) ++hi }
            lanes.keyLow = view.keyLow = Math.max(0, lo); lanes.keyHigh = view.keyHigh = Math.min(127, hi)
        } else {
            lanes.noteData = view.noteData = new ArrayBuffer(0)
        }
        hiddenParts = 0
        manualStart = 0
    }
    Connections { target: roll.controller; function onRollChanged() { roll.unpack() } }
    readonly property bool drumsOnPiano: !controller || controller.drumsOnPiano
    onDrumsOnPianoChanged: { const t = manualStart, h = hiddenParts; unpack(); manualStart = t; hiddenParts = h }
    Component.onCompleted: unpack()

    Rectangle { anchors.fill: parent; color: "#0b0d12" }

    // lanes, beat lines, the drum column and the loop
    PianoRollView {
        id: lanes
        anchors.fill: parent
        foreground: false
        visible: roll.ready
        now: roll.now
        viewSeconds: roll.viewSeconds
        loopStart: roll.loopStart
        loopEnd: roll.loopEnd
        drumsOnPiano: roll.drumsOnPiano
    }

    FrameAnimation {
        running: roll.visible && !!roll.controller
        property real last: -1
        property real stamp: 0
        onTriggered: {
            // the controller publishes the position at 30 Hz: between updates, carry it forward by the clock
            const raw = roll.controller.rollPosition, t = Date.now()
            if (raw !== last) { last = raw; stamp = t }
            let p = !roll.controller.paused ? raw + Math.min(t - stamp, 50) / 1000 : raw
            // fold it into the loop the way the controller folds rollPosition
            if (roll.hasLoop && p > roll.loopEnd) p = roll.loopStart + (p - roll.loopStart) % (roll.loopEnd - roll.loopStart)
            roll.shown = p
        }
    }

    // Text, positioned from the views' layout. Each y is the baseline the Canvas gave ctx.fillText, less baselineOffset.
    readonly property string fontFamily: theme ? theme.fontFamily : ""
    readonly property real beatStep: viewSeconds > 20 ? 10 : viewSeconds > 8 ? 4 : viewSeconds > 4 ? 2 : viewSeconds > 1.5 ? 1 : 0.5
    readonly property real loopStart: controller ? controller.rollLoopStart : -1
    readonly property real loopEnd: controller ? controller.rollLoopEnd : -1
    readonly property bool hasLoop: loopStart >= 0 && loopEnd > loopStart
    function yOf(time) { return view.keyTop - (time - now) * view.pixelsPerSecond }

    // under the notes: the time at each beat line, and the loop's edges
    Repeater {
        model: roll.ready ? Math.ceil(roll.viewSeconds / roll.beatStep) + 1 : 0
        Text {
            readonly property real s: (Math.ceil(roll.now / roll.beatStep) + index) * roll.beatStep
            visible: s <= roll.now + roll.viewSeconds
            x: 6; y: Math.round(roll.yOf(s)) + 0.5 - 3 - baselineOffset
            text: Math.floor(s / 60) + ":" + ("0" + Math.floor(s % 60)).slice(-2)
            color: "#47ffffff"; font.pixelSize: 10; font.family: roll.fontFamily
        }
    }
    Text {
        visible: roll.ready && roll.hasLoop && roll.loopStart >= roll.now && roll.loopStart <= roll.now + roll.viewSeconds
        x: roll.width - 78; y: roll.yOf(roll.loopStart) - 5 - baselineOffset
        text: "LOOP START"; color: "#d9ffc857"; font.pixelSize: 10; font.family: roll.fontFamily
    }
    Text {
        visible: roll.ready && roll.hasLoop && roll.loopEnd >= roll.now && roll.loopEnd <= roll.now + roll.viewSeconds
        x: roll.width - 66; y: roll.yOf(roll.loopEnd) - 5 - baselineOffset
        text: "LOOP END"; color: "#d9ffc857"; font.pixelSize: 10; font.family: roll.fontFamily
    }

    // the falling notes and the keyboard
    PianoRollView {
        id: view
        anchors.fill: parent
        visible: roll.ready
        now: roll.now
        viewSeconds: roll.viewSeconds
        hiddenParts: roll.hiddenParts
        drumsOnPiano: roll.drumsOnPiano
        accent: roll.theme ? roll.theme.accent : "#46e0b0"
    }

    // over them: the octave names on the keys, the drum pad's name and the hints
    Repeater {
        model: roll.ready ? view.octaveLabels : []
        Text {
            x: modelData.x; y: roll.height - 6 - baselineOffset
            text: modelData.text
            color: modelData.lit ? "#99000000" : "#7a828b"; font.pixelSize: 9; font.family: roll.fontFamily
        }
    }
    Text {
        visible: roll.ready && view.hasDrums
        x: view.keysWidth + 6; y: view.keyTop + (roll.height - view.keyTop) / 2 + 4 - baselineOffset
        text: "DRUMS"; font.pixelSize: 10; font.family: roll.fontFamily
        color: view.drumsLit ? "#0b0d12" : (roll.theme ? roll.theme.muted : "gray")
    }
    Text {
        visible: roll.ready
        x: view.keysWidth - 160; y: 14 - baselineOffset
        text: Math.round(roll.viewSeconds * 1000) + " ms ahead · scroll to zoom" + (roll.following ? "" : " · drag to scroll")
        color: "#66ffffff"; font.pixelSize: 10; font.family: roll.fontFamily
    }
    Text {
        visible: roll.ready && !!roll.controller && roll.controller.loopPass > 1
        x: view.keysWidth - 160; y: 28 - baselineOffset
        text: "loop pass " + (roll.controller ? roll.controller.loopPass : 0)
        color: "#66ffffff"; font.pixelSize: 10; font.family: roll.fontFamily
    }

    MouseArea {
        anchors.fill: parent
        property real pressY: 0
        property real pressStart: 0
        onPressed: function (m) { pressY = m.y; pressStart = roll.manualStart }
        onPositionChanged: function (m) {
            if (roll.following || !roll.controller || roll.controller.rollSeconds <= 0) return
            const pxPerSec = Math.max(1, roll.height - 56) / roll.viewSeconds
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
