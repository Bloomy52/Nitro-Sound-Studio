import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// The window of Nitro Sound Studio: a view of StudioController (the `studio` context property). It holds no state of its own
// beyond what is on screen: every control reads a property and calls a slot.
ApplicationWindow {
    id: win
    width: 1360; height: 840
    minimumWidth: 1180; minimumHeight: 680
    visible: true
    title: studio.hasArchive ? studio.archiveName + " — Nitro Sound Studio" : "Nitro Sound Studio"
    color: theme.base
    font.family: Qt.platform.os === "osx" ? "SF Pro" : Qt.platform.os === "windows" ? "Segoe UI" : "sans-serif"
    font.pixelSize: 13

    QtObject {
        id: theme
        readonly property color base: "#0b0f13"
        readonly property color panel: "#121920"
        readonly property color raised: "#1a242d"
        readonly property color hover: "#233140"
        readonly property color line: "#263441"
        readonly property color text: "#e6edf3"
        readonly property color muted: "#8b9aa8"
        readonly property color accent: "#46e0b0"     // mint: the playhead, what is playing
        readonly property color accentInk: "#032a1f"
        readonly property color cool: "#5aa9ff"
        readonly property color warm: "#ffc857"
        readonly property color danger: "#ff7a90"
        readonly property color rowDark: "#0e1419"
        readonly property color rowLight: "#10171d"
        readonly property color grid: "#1d2832"
        readonly property string fontFamily: win.font.family
    }

    onClosing: studio.stop()

    component Label2: Label { color: theme.text }
    component Caps: Label { color: theme.muted; font.pixelSize: 10; font.letterSpacing: 1.5; font.weight: Font.DemiBold }
    component Card: Rectangle { color: theme.panel; radius: 8; border.color: theme.line }
    component Btn: Button {
        id: b
        property bool primary: false
        property color tint: theme.accent
        implicitHeight: 32
        padding: 12
        hoverEnabled: true
        contentItem: Text {
            text: b.text; color: !b.enabled ? theme.muted : b.primary ? theme.accentInk : theme.text
            font.pixelSize: 13; font.weight: Font.Medium
            horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
            opacity: b.enabled ? 1 : 0.5
        }
        background: Rectangle {
            radius: 6
            color: !b.enabled ? theme.panel : b.primary ? (b.down ? Qt.darker(b.tint, 1.2) : b.hovered ? Qt.lighter(b.tint, 1.1) : b.tint)
                                                       : (b.down ? theme.hover : b.hovered ? theme.hover : theme.raised)
            border.color: b.activeFocus ? theme.cool : b.primary ? "transparent" : theme.line
        }
    }

    // ---- keyboard ------------------------------------------------------------------------------------------------
    Shortcut { sequences: [StandardKey.Open]; onActivated: studio.browse() }
    Shortcut { sequences: [StandardKey.Find]; enabled: studio.hasArchive; onActivated: { search.forceActiveFocus(); search.selectAll() } }
    Shortcut { sequence: "Space"; enabled: studio.canPlay && !search.activeFocus; onActivated: studio.play() }
    Shortcut {
        sequence: "Toggle Media Play/Pause"
        enabled: Qt.platform.os !== "osx" && studio.canPlay
        autoRepeat: false
        onActivated: studio.play()
    }
    Shortcut {
        sequence: "Media Play"
        enabled: Qt.platform.os !== "osx" && studio.canPlay && (!studio.active || studio.paused)
        autoRepeat: false
        onActivated: studio.play()
    }
    Shortcut {
        sequence: "Media Pause"
        enabled: Qt.platform.os !== "osx" && studio.active && !studio.paused
        autoRepeat: false
        onActivated: studio.play()
    }
    Shortcut { sequence: "Escape"; onActivated: { if (search.activeFocus) list.forceActiveFocus(); else studio.stop() } }
    Shortcut { sequence: "Up"; enabled: !search.activeFocus; onActivated: studio.selectNext(-1) }
    Shortcut { sequence: "Down"; enabled: !search.activeFocus; onActivated: studio.selectNext(1) }
    Shortcut { sequence: "R"; enabled: !search.activeFocus; onActivated: studio.setRepeat(!studio.repeat) }
    Shortcut { sequences: ["Ctrl+1", "Meta+1"]; onActivated: studio.setTab("sequences") }
    Shortcut { sequences: ["Ctrl+2", "Meta+2"]; onActivated: studio.setTab("effects") }
    Shortcut { sequences: ["Ctrl+3", "Meta+3"]; onActivated: studio.setTab("streams") }
    Shortcut { sequences: ["Ctrl+4", "Meta+4"]; onActivated: studio.setTab("banks") }

    DropArea {
        anchors.fill: parent
        keys: ["text/uri-list"]
        onDropped: function (drop) { if (drop.hasUrls) studio.openArchive(drop.urls[0].toString()) }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // ---- top bar -------------------------------------------------------------------------------------------
        Rectangle {
            Layout.fillWidth: true; Layout.preferredHeight: 56
            color: theme.panel
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: theme.line }
            RowLayout {
                anchors.fill: parent; anchors.leftMargin: 16; anchors.rightMargin: 16; spacing: 12
                Rectangle {
                    width: 34; height: 34; radius: 8; color: theme.accent
                    Text { anchors.centerIn: parent; text: "DS"; color: theme.accentInk; font.pixelSize: 15; font.weight: Font.Black }
                }
                ColumnLayout {
                    spacing: 0
                    Label2 { text: "Nitro Sound Studio"; font.pixelSize: 15; font.weight: Font.DemiBold }
                    Label { text: studio.hasArchive ? studio.archiveSummary : qsTr("Nitro sound data"); color: theme.muted; font.pixelSize: 11 }
                }
                Item { Layout.fillWidth: true }
                Btn { id: openButton; text: qsTr("Open…"); primary: true; onClicked: studio.browse() }
                Btn {
                    text: qsTr("Recent"); enabled: studio.recent.length > 0
                    onClicked: recentMenu.popup(x, y + height)
                    Menu {
                        id: recentMenu
                        Instantiator {
                            model: studio.recent
                            delegate: MenuItem { text: modelData; onTriggered: studio.openArchive(modelData) }
                            onObjectAdded: function (i, o) { recentMenu.insertItem(i, o) }
                            onObjectRemoved: function (i, o) { recentMenu.removeItem(o) }
                        }
                    }
                }
                Btn {
                    text: studio.songNames !== "" ? qsTr("Names: %1").arg(studio.songNames) : qsTr("Names")
                    onClicked: namesMenu.popup(x, y + height)
                    Menu {
                        id: namesMenu
                        Instantiator {
                            model: studio.songNamesOptions
                            delegate: MenuItem {
                                text: modelData.label
                                checkable: true; autoExclusive: true
                                checked: studio.songNamesChoice === modelData.value
                                onTriggered: studio.setSongNames(modelData.value)
                            }
                            onObjectAdded: function (i, o) { namesMenu.insertItem(i, o) }
                            onObjectRemoved: function (i, o) { namesMenu.removeItem(o) }
                        }
                        MenuSeparator { visible: studio.songNamesSuggestion !== "" }
                        MenuItem {
                            visible: studio.songNamesSuggestion !== ""
                            height: visible ? implicitHeight : 0
                            text: qsTr("Looks like %1: use its names").arg(studio.songNamesSuggestion)
                            onTriggered: studio.useSuggestedSongNames()
                        }
                    }
                }
                Btn { text: qsTr("Close"); enabled: studio.hasArchive; onClicked: studio.closeArchive() }
            }
        }

        // ---- empty state -----------------------------------------------------------------------------------------
        Item {
            Layout.fillWidth: true; Layout.fillHeight: true
            visible: !studio.hasArchive
            ColumnLayout {
                anchors.centerIn: parent; spacing: 14; width: 460
                Rectangle {
                    Layout.alignment: Qt.AlignHCenter; width: 88; height: 88; radius: 20; color: theme.panel; border.color: theme.line
                    Text { anchors.centerIn: parent; text: "♪"; color: theme.accent; font.pixelSize: 44 }
                }
                Label2 { Layout.alignment: Qt.AlignHCenter; text: qsTr("Open a sound archive"); font.pixelSize: 22; font.weight: Font.DemiBold }
                Label {
                    Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.WordWrap
                    color: theme.muted
                    text: qsTr("Drop a .sdat file on this window, or press Open. You can play its sequences, effects and streams, see the notes of a song, and export to WAV, MIDI and SoundFont.")
                }
                Btn { Layout.alignment: Qt.AlignHCenter; text: qsTr("Open a .sdat…"); primary: true; onClicked: studio.browse() }
                Label {
                    Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.WordWrap
                    visible: studio.error !== ""; text: studio.error; color: theme.danger
                }
            }
        }

        // ---- the workspace ---------------------------------------------------------------------------------------
        RowLayout {
            Layout.fillWidth: true; Layout.fillHeight: true
            visible: studio.hasArchive
            spacing: 0

            // library
            Rectangle {
                Layout.preferredWidth: 310; Layout.fillHeight: true; color: theme.panel
                Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: theme.line }
                ColumnLayout {
                    anchors.fill: parent; anchors.margins: 12; spacing: 10
                    Row {
                        Layout.fillWidth: true; spacing: 4
                        Repeater {
                            model: [{ k: "sequences", t: qsTr("Songs") }, { k: "effects", t: qsTr("Effects") },
                                    { k: "streams", t: qsTr("Streams") }, { k: "banks", t: qsTr("Banks") }]
                            delegate: Rectangle {
                                width: (parent.width - 12) / 4; height: 46; radius: 6
                                readonly property bool on: studio.tab === modelData.k
                                color: on ? theme.raised : "transparent"
                                border.color: on ? theme.accent : theme.line
                                Column {
                                    anchors.centerIn: parent
                                    Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.t; color: on ? theme.text : theme.muted; font.pixelSize: 12; font.weight: Font.Medium }
                                    Text { anchors.horizontalCenter: parent.horizontalCenter; text: studio.counts[modelData.k]; color: on ? theme.accent : theme.muted; font.pixelSize: 11 }
                                }
                                MouseArea { anchors.fill: parent; onClicked: studio.setTab(modelData.k) }
                            }
                        }
                    }
                    TextField {
                        id: search
                        Layout.fillWidth: true
                        placeholderText: qsTr("Search the list")
                        color: theme.text; placeholderTextColor: theme.muted
                        selectByMouse: true
                        background: Rectangle { radius: 6; color: theme.base; border.color: search.activeFocus ? theme.cool : theme.line }
                        onTextChanged: studio.search(text)
                        Keys.onDownPressed: { list.forceActiveFocus(); studio.selectNext(1) }
                    }
                    ListView {
                        id: list
                        Layout.fillWidth: true; Layout.fillHeight: true
                        clip: true; model: studio.entries; spacing: 2
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: ScrollBar { }
                        onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)
                        delegate: Rectangle {
                            id: row
                            width: list.width - 8; height: 46; radius: 6
                            readonly property bool chosen: studio.selection === modelData.id
                            color: chosen ? theme.raised : rowMouse.containsMouse ? theme.hover : "transparent"
                            border.color: chosen ? theme.accent : "transparent"
                            Rectangle { visible: row.chosen; width: 3; height: parent.height - 14; radius: 2; color: theme.accent; x: 4; anchors.verticalCenter: parent.verticalCenter }
                            Column {
                                anchors.verticalCenter: parent.verticalCenter; x: 16; width: parent.width - 28
                                Text { text: modelData.title; color: theme.text; font.pixelSize: 13; elide: Text.ElideRight; width: parent.width }
                                Text { text: modelData.subtitle; color: theme.muted; font.pixelSize: 11; elide: Text.ElideRight; width: parent.width }
                            }
                            MouseArea {
                                id: rowMouse; anchors.fill: parent; hoverEnabled: true
                                onClicked: studio.select(modelData.id)
                                onDoubleClicked: { studio.select(modelData.id); if (studio.canPlay && !studio.active) studio.play() }
                            }
                            ToolTip.visible: rowMouse.containsMouse && modelData.original !== ""
                            ToolTip.delay: 600
                            ToolTip.text: qsTr("Original name: %1").arg(modelData.original)
                        }
                        Label {
                            anchors.centerIn: parent; visible: list.count === 0; color: theme.muted
                            text: search.text !== "" ? qsTr("Nothing matches.") : qsTr("Nothing of this kind in the archive.")
                        }
                    }
                }
            }

            // stage + transport
            ColumnLayout {
                Layout.fillWidth: true; Layout.fillHeight: true; spacing: 0

                ColumnLayout {
                    Layout.fillWidth: true; Layout.fillHeight: true; Layout.margins: 16; spacing: 12

                    RowLayout {
                        Layout.fillWidth: true; spacing: 12
                        ColumnLayout {
                            Layout.fillWidth: true; spacing: 2
                            Label2 { text: studio.selection === "" ? qsTr("Nothing selected") : studio.title; font.pixelSize: 24; font.weight: Font.DemiBold; elide: Text.ElideRight; Layout.fillWidth: true }
                            Label { text: studio.selection === "" ? qsTr("Pick an entry from the list.") : studio.subtitle; color: theme.muted }
                        }
                        Rectangle {
                            visible: studio.selection !== ""
                            radius: 10; height: 22; width: stateText.width + 20
                            color: studio.state === "Playing" ? theme.accent : studio.state === "Error" ? theme.danger : theme.raised
                            Text {
                                id: stateText; anchors.centerIn: parent; text: studio.state
                                color: studio.state === "Playing" || studio.state === "Error" ? theme.accentInk : theme.muted
                                font.pixelSize: 11; font.weight: Font.DemiBold
                            }
                        }
                    }

                    // track chips (sequences and effects)
                    Flow {
                        Layout.fillWidth: true; spacing: 6
                        visible: studio.rollParts !== 0 && studio.kind !== "stream"
                        Repeater {
                            model: 16
                            delegate: Rectangle {
                                readonly property bool present: (studio.rollParts >> index) & 1
                                readonly property bool hidden: (roll.hiddenParts >> index) & 1
                                readonly property bool lit: (roll.activeParts >> index) & 1
                                visible: present
                                width: 46; height: 24; radius: 12
                                color: lit ? Qt.hsla(((index * 137.508 + 160) % 360) / 360, 0.9, 0.62, 1) : theme.raised
                                border.color: hidden ? theme.line : Qt.hsla(((index * 137.508 + 160) % 360) / 360, 0.7, 0.58, 1)
                                opacity: hidden ? 0.45 : 1
                                Text { anchors.centerIn: parent; text: "T" + (index + 1); color: lit ? "#06121a" : theme.text; font.pixelSize: 11; font.weight: Font.DemiBold }
                                MouseArea { anchors.fill: parent; onClicked: roll.hiddenParts = roll.hiddenParts ^ (1 << index) }
                            }
                        }
                        Rectangle {
                            visible: studio.rollHasDrums
                            height: 24; width: drumToggleText.width + 20; radius: 12
                            color: theme.raised; border.color: theme.line
                            Text {
                                id: drumToggleText; anchors.centerIn: parent; color: theme.text; font.pixelSize: 11; font.weight: Font.DemiBold
                                text: studio.drumsOnPiano ? qsTr("Drums: on piano") : qsTr("Drums: own box")
                            }
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: studio.setDrumsOnPiano(!studio.drumsOnPiano) }
                        }
                        Label { text: qsTr("Click a track to hide it from the roll"); color: theme.muted; font.pixelSize: 11; height: 24; verticalAlignment: Text.AlignVCenter }
                    }

                    Card {
                        Layout.fillWidth: true; Layout.fillHeight: true
                        clip: true
                        PianoRoll {
                            id: roll
                            anchors.fill: parent; anchors.margins: 1
                            controller: studio; theme: theme
                            visible: studio.kind === "sequence" || studio.kind === "effect" || studio.kind === ""
                        }
                        Waveform {
                            anchors.fill: parent; anchors.margins: 1
                            controller: studio; theme: theme
                            visible: studio.kind === "stream"
                        }
                        ColumnLayout {
                            anchors.centerIn: parent; width: parent.width - 80; spacing: 8
                            visible: studio.kind === "bank"
                            Label2 { Layout.alignment: Qt.AlignHCenter; text: qsTr("Instrument bank"); font.pixelSize: 18; font.weight: Font.DemiBold }
                            Label {
                                Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.WordWrap; color: theme.muted
                                text: qsTr("A bank holds the instruments a sequence plays. It makes no sound on its own: export it as a SoundFont to use it in any sampler or DAW.")
                            }
                        }
                    }
                }

                // transport
                Rectangle {
                    Layout.fillWidth: true; Layout.preferredHeight: 84; color: theme.panel
                    Rectangle { width: parent.width; height: 1; color: theme.line }
                    RowLayout {
                        anchors.fill: parent; anchors.leftMargin: 16; anchors.rightMargin: 16; spacing: 12
                        Rectangle {
                            id: playButton
                            width: 36; height: 36; radius: 18
                            enabled: studio.canPlay
                            color: !enabled ? theme.raised : playArea.containsMouse ? theme.hover : theme.raised
                            border.color: enabled ? theme.accent : theme.line
                            opacity: enabled ? 1 : 0.5
                            Text {
                                anchors.centerIn: parent; color: theme.accent; font.pixelSize: 14
                                text: studio.active && !studio.paused ? "❚❚" : "▶"
                                anchors.horizontalCenterOffset: studio.active && !studio.paused ? 0 : 2
                            }
                            MouseArea { id: playArea; anchors.fill: parent; hoverEnabled: true; enabled: parent.enabled; onClicked: studio.play(); cursorShape: Qt.PointingHandCursor }
                            Accessible.name: studio.active && !studio.paused ? qsTr("Pause") : qsTr("Play")
                            Accessible.role: Accessible.Button
                        }
                        Btn { text: "■"; enabled: studio.active; onClicked: studio.stop(); Accessible.name: qsTr("Stop") }
                        Btn {
                            text: "⟲"; checkable: true; checked: studio.repeat
                            ToolTip.visible: hovered; ToolTip.text: qsTr("Repeat (R)")
                            Accessible.name: qsTr("Repeat")
                            onClicked: studio.setRepeat(checked)
                            background: Rectangle { radius: 6; color: studio.repeat ? theme.hover : theme.raised; border.color: studio.repeat ? theme.accent : theme.line }
                        }
                        Label2 { text: studio.clock; font.family: Qt.platform.os === "osx" ? "Menlo" : "monospace"; Layout.preferredWidth: 112 }
                        // seek: streams only (a sequence is a program, not a recording)
                        Slider {
                            id: seekBar
                            Layout.fillWidth: true
                            enabled: studio.seekable
                            from: 0; to: Math.max(0.01, studio.duration)
                            value: studio.seekable ? studio.position : 0
                            onMoved: studio.seek(value)
                            ToolTip.visible: hovered && !studio.seekable && studio.selection !== ""
                            ToolTip.text: qsTr("Sequences are played note by note, so only streams can seek")
                            background: Rectangle {
                                x: seekBar.leftPadding; y: seekBar.topPadding + seekBar.availableHeight / 2 - height / 2
                                width: seekBar.availableWidth; height: 4; radius: 2; color: theme.raised
                                Rectangle { width: seekBar.visualPosition * parent.width; height: parent.height; radius: 2; color: theme.accent }
                            }
                            handle: Rectangle {
                                visible: seekBar.enabled
                                x: seekBar.leftPadding + seekBar.visualPosition * (seekBar.availableWidth - width)
                                y: seekBar.topPadding + seekBar.availableHeight / 2 - height / 2
                                width: 14; height: 14; radius: 7; color: theme.text
                            }
                        }
                        // level meters
                        Column {
                            spacing: 3; Layout.preferredWidth: 70
                            Repeater {
                                model: [studio.levelLeft, studio.levelRight]
                                delegate: Rectangle {
                                    width: 70; height: 6; radius: 3; color: theme.raised
                                    Rectangle {
                                        width: parent.width * Math.min(1, modelData); height: parent.height; radius: 3
                                        color: modelData > 0.9 ? theme.danger : modelData > 0.7 ? theme.warm : theme.accent
                                    }
                                }
                            }
                        }
                        Label { text: qsTr("Vol"); color: theme.muted; font.pixelSize: 11 }
                        Slider {
                            id: volume
                            Layout.preferredWidth: 90
                            from: 0; to: 100; stepSize: 1; value: studio.volume
                            onMoved: studio.setVolume(Math.round(value))
                            background: Rectangle {
                                x: volume.leftPadding; y: volume.topPadding + volume.availableHeight / 2 - height / 2
                                width: volume.availableWidth; height: 4; radius: 2; color: theme.raised
                                Rectangle { width: volume.visualPosition * parent.width; height: parent.height; radius: 2; color: theme.cool }
                            }
                            handle: Rectangle {
                                x: volume.leftPadding + volume.visualPosition * (volume.availableWidth - width)
                                y: volume.topPadding + volume.availableHeight / 2 - height / 2
                                width: 14; height: 14; radius: 7; color: theme.text
                            }
                        }
                        Label { text: studio.volume + "%"; color: theme.muted; Layout.preferredWidth: 34 }
                    }
                }
            }

            // inspector
            Rectangle {
                Layout.preferredWidth: 290; Layout.fillHeight: true; color: theme.panel
                Rectangle { width: 1; height: parent.height; color: theme.line }
                Flickable {
                    anchors.fill: parent; anchors.margins: 14
                    contentHeight: inspector.height; clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    ColumnLayout {
                        id: inspector
                        width: parent.width - 4; spacing: 14

                        ColumnLayout {
                            Layout.fillWidth: true; spacing: 6
                            Caps { text: qsTr("DETAILS") }
                            Label { visible: studio.details.length === 0; text: qsTr("Select an entry."); color: theme.muted }
                            Repeater {
                                model: studio.details
                                delegate: RowLayout {
                                    Layout.fillWidth: true
                                    Label { text: modelData.label; color: theme.muted; font.pixelSize: 12; Layout.preferredWidth: 100 }
                                    Label { text: modelData.value; color: theme.text; font.pixelSize: 12; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                                }
                            }
                        }

                        Rectangle { Layout.fillWidth: true; height: 1; color: theme.line }

                        ColumnLayout {
                            Layout.fillWidth: true; spacing: 8
                            Caps { text: qsTr("EXPORT") }
                            Btn { Layout.fillWidth: true; text: qsTr("Export WAV…"); enabled: studio.canExportWav && !studio.exportBusy; onClicked: studio.exportWav() }
                            ColumnLayout {
                                Layout.fillWidth: true; spacing: 4; visible: studio.kind === "sequence" || studio.kind === "effect"
                                Label { text: qsTr("WAV loop count"); color: theme.muted; font.pixelSize: 12 }
                                Row {
                                    spacing: 4
                                    Repeater {
                                        model: [1, 2, 3, 4, 8]
                                        delegate: Rectangle {
                                            width: 44; height: 26; radius: 5
                                            readonly property bool on: studio.wavLoops === modelData
                                            color: on ? theme.hover : theme.raised; border.color: on ? theme.accent : theme.line
                                            Text { anchors.centerIn: parent; text: modelData; color: on ? theme.text : theme.muted; font.pixelSize: 12 }
                                            MouseArea { anchors.fill: parent; onClicked: studio.setWavLoops(modelData) }
                                        }
                                    }
                                }
                            }
                            Btn { Layout.fillWidth: true; text: qsTr("Export MIDI…"); enabled: studio.canExportMidi && !studio.exportBusy; onClicked: studio.exportMidi() }
                            CheckBox {
                                Layout.fillWidth: true; visible: studio.canExportMidi
                                text: qsTr("Loop markers in MIDI"); checked: studio.loopMarkers
                                onToggled: studio.setLoopMarkers(checked)
                                contentItem: Text { text: parent.text; color: theme.muted; font.pixelSize: 12; leftPadding: parent.indicator.width + 6; verticalAlignment: Text.AlignVCenter }
                            }
                            Btn { Layout.fillWidth: true; text: qsTr("Export SoundFont…"); enabled: studio.canExportSoundFont && !studio.exportBusy; onClicked: studio.exportSoundFont() }
                            Label {
                                Layout.fillWidth: true; wrapMode: Text.WordWrap; font.pixelSize: 11
                                visible: studio.midiNote !== "" && !(studio.canExportMidi && studio.canExportSoundFont)
                                color: theme.warm; text: studio.midiNote
                            }
                            Label { visible: studio.exportBusy; text: qsTr("Exporting…"); color: theme.accent }
                        }

                        Rectangle { Layout.fillWidth: true; height: 1; color: theme.line; visible: messages.visible }

                        ColumnLayout {
                            id: messages
                            Layout.fillWidth: true; spacing: 6
                            visible: studio.error !== "" || studio.status !== "" || studio.warnings.length > 0
                            RowLayout {
                                Caps { text: qsTr("MESSAGES"); Layout.fillWidth: true }
                                Label {
                                    text: qsTr("Clear"); color: theme.cool; font.pixelSize: 11
                                    visible: studio.error !== "" || studio.status !== ""
                                    MouseArea { anchors.fill: parent; onClicked: studio.clearMessages() }
                                }
                            }
                            Label { Layout.fillWidth: true; visible: studio.error !== ""; text: studio.error; color: theme.danger; wrapMode: Text.WordWrap; font.pixelSize: 12 }
                            Label { Layout.fillWidth: true; visible: studio.status !== ""; text: studio.status; color: theme.accent; wrapMode: Text.WordWrap; font.pixelSize: 12 }
                            Repeater {
                                model: studio.warnings
                                delegate: Label { Layout.fillWidth: true; text: "⚠ " + modelData; color: theme.warm; wrapMode: Text.WordWrap; font.pixelSize: 11 }
                            }
                        }
                    }
                }
            }
        }
    }
}
