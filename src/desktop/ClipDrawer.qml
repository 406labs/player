import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Rectangle {
    id: drawer
    required property real availableHeight
    readonly property bool editingText: clips.editing && (first.typing || last.typing || nameField.activeFocus)
    readonly property bool editable: clips.editing && !clips.running && !clips.output && clips.modes.length > 0
    readonly property bool valid: first.valid && last.valid
    readonly property bool narrow: width < 680
    readonly property string digits: Qt.platform.os === "windows" ? "Consolas" : Qt.platform.os === "osx" ? "Menlo" : "monospace"
    color: ui.panel
    height: Math.max(0, Math.min(form.implicitHeight + 24, availableHeight * .76))
    Rectangle { width: parent.width; height: 1; color: ui.border }
    MouseArea { anchors.fill: parent; onPressed: drawer.forceActiveFocus() }
    Connections {
        target: clips
        function onPrepared() {
            strip.editEnd = false
            nameField.text = clips.name
            outputMode.currentIndex = 0
            caption.currentIndex = clips.selectedSubtitle
            scroll.contentY = 0
            strip.fit()
        }
        function onRangeChanged() { first.refresh(); last.refresh() }
        function onSubtitleSuggested(subtitle) { caption.currentIndex = subtitle }
    }
    component Hint: Text {
        color: ui.muted; font.pixelSize: 11; textFormat: Text.PlainText; elide: Text.ElideRight
    }
    component SmallButton: SettingsButton {
        required property string help
        Accessible.name: help
        ToolTip.visible: hovered; ToolTip.text: help; ToolTip.delay: 400
    }
    component Boundary: Row {
        id: edge
        required property bool trailing
        readonly property string title: trailing ? qsTr("End") : qsTr("Start")
        readonly property bool typing: entry.activeFocus
        readonly property real value: trailing ? clips.end : clips.start
        readonly property real parsed: nav.parseTime(entry.text)
        readonly property bool valid: parsed >= 0 && (trailing ? parsed > clips.start : parsed < clips.end)
        spacing: 5
        enabled: drawer.editable
        function refresh() { entry.text = clips.timestamp(value) }
        function change(time) {
            clips.adjust(trailing, time)
            if (value < strip.origin || value > strip.origin + strip.span) strip.fit()
        }
        Hint { text: edge.title; anchors.verticalCenter: parent.verticalCenter }
        SettingsField {
            id: entry
            objectName: edge.trailing ? "clipEnd" : "clipStart"
            Accessible.name: qsTr("Clip %1").arg(edge.title)
            width: 106; font.pixelSize: 12; font.family: drawer.digits
            color: edge.valid ? ui.text : "#eb5252"
            placeholderText: "mm:ss.mmm"; selectByMouse: true
            onTextEdited: if (clips.previewing) clips.preview()
            onEditingFinished: if (edge.valid && Math.abs(edge.parsed - edge.value) >= .001) {
                edge.change(edge.parsed)
                strip.fit()
            }
            Keys.onEscapePressed: { edge.refresh(); drawer.forceActiveFocus() }
        }
        SmallButton {
            text: "−"; help: qsTr("Move %1 back one frame").arg(edge.title)
            onClicked: edge.change(edge.value - clips.step)
        }
        SmallButton {
            text: "+"; help: qsTr("Move %1 forward one frame").arg(edge.title)
            onClicked: edge.change(edge.value + clips.step)
        }
        SmallButton {
            text: "◎"; help: qsTr("Set %1 to the playhead").arg(edge.title)
            onClicked: { edge.change(playback.position); strip.fit() }
        }
    }
    component ZoomControls: Row {
        spacing: 8; enabled: drawer.editable
        SettingsButton { text: qsTr("Fit selection"); onClicked: strip.fit() }
        SettingsButton { text: qsTr("Full video"); onClicked: strip.viewport(0, clips.duration) }
        SmallButton { text: "−"; help: qsTr("Zoom out"); onClicked: strip.zoom(2, .5) }
        SmallButton { text: "+"; help: qsTr("Zoom in"); onClicked: strip.zoom(.5, .5) }
    }
    Flickable {
        id: scroll
        anchors.fill: parent
        clip: true; contentHeight: form.implicitHeight + 24
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.VerticalFlick
        ScrollBar.vertical: ScrollBar {}
        Column {
            id: form
            x: 16; y: 12; width: Math.max(0, parent.width - 32); spacing: 10
            RowLayout {
                width: parent.width; spacing: 10
                Glyph { symbol: "scissors"; ink: ui.text; Layout.preferredWidth: 18; Layout.preferredHeight: 18 }
                Text { text: qsTr("Trim clip"); font.pixelSize: 14; font.bold: true; color: ui.text }
                Hint {
                    Layout.fillWidth: true; Layout.minimumWidth: 0
                    text: clips.timestamp(clips.end - clips.start); font.family: drawer.digits
                }
                SettingsButton {
                    objectName: "clipPreview"
                    enabled: drawer.editable && drawer.valid
                    text: clips.previewing ? qsTr("Stop preview") : qsTr("Play selection")
                    onClicked: clips.preview()
                }
                ZoomControls { visible: form.width >= 540 }
                SmallButton {
                    text: "×"; objectName: "clipClose"
                    help: clips.running ? qsTr("Hide export progress") : qsTr("Close clip editor")
                    onClicked: clips.toggle()
                }
            }
            ZoomControls { visible: form.width < 540 }
            Item {
                id: strip
                objectName: "clipTimeline"
                activeFocusOnTab: true
                property bool editEnd: false
                Accessible.name: editEnd ? qsTr("Clip end") : qsTr("Clip start")
                Keys.onPressed: event => {
                    if (!visible || (event.key !== Qt.Key_Left && event.key !== Qt.Key_Right)
                        || event.modifiers & (Qt.ControlModifier | Qt.MetaModifier | Qt.AltModifier)) return
                    event.accepted = true
                    const edge = editEnd ? last : first
                    const delta = event.modifiers & Qt.ShiftModifier ? 1 : clips.step
                    edge.change(edge.value + (event.key === Qt.Key_Left ? -delta : delta))
                }
                width: parent.width; height: 82
                enabled: drawer.editable
                property real origin: 0
                property real span: 1
                property real framesStart: 0
                property real framesWidth: 1
                readonly property real leftEdge: (clips.start - origin) / span * track.width
                readonly property real rightEdge: (clips.end - origin) / span * track.width
                function viewport(start, length) {
                    span = Math.max(.001, Math.min(clips.duration, Math.max(1, length)))
                    origin = Math.max(0, Math.min(clips.duration - span, start))
                    refresh.restart()
                }
                function fit() {
                    let length = Math.min(clips.duration, Math.max(10, (clips.end - clips.start) * 1.8))
                    viewport((clips.start + clips.end - length) / 2, length)
                }
                function zoom(factor, at) {
                    let length = Math.min(clips.duration, Math.max(1, span * factor))
                    viewport(origin + (span - length) * at, length)
                }
                Timer {
                    id: refresh; interval: 120
                    onTriggered: { strip.framesStart = strip.origin; strip.framesWidth = strip.span }
                }
                Repeater {
                    model: strip.width < 400 ? 3 : 5
                    Hint {
                        required property int index
                        readonly property real at: index / (strip.width < 400 ? 2 : 4)
                        text: nav.timestamp(strip.origin + strip.span * at, strip.span < 10)
                        x: (strip.width - width) * at; font.pixelSize: 10; font.family: drawer.digits
                    }
                }
                Rectangle {
                    id: track
                    x: 12; y: 22; width: Math.max(1, parent.width - 24); height: 48; color: ui.track
                    readonly property real from: Math.max(0, Math.min(width, strip.leftEdge))
                    readonly property real to: Math.max(0, Math.min(width, strip.rightEdge))
                    Repeater {
                        model: clips.editing && clips.hasVideo ? 8 : 0
                        Image {
                            required property int index
                            x: width * index; width: track.width / 8; height: track.height
                            fillMode: Image.PreserveAspectCrop; clip: true; asynchronous: true
                            opacity: .8
                            source: clips.thumbnail(strip.framesStart + (index + .5) * strip.framesWidth / 8)
                        }
                    }
                    Rectangle { width: track.from; height: parent.height; color: "#a6000000" }
                    Rectangle { x: track.to; width: parent.width - x; height: parent.height; color: "#a6000000" }
                    Rectangle {
                        x: track.from; width: track.to - x; y: -4; height: parent.height + 8
                        border.color: ui.accent; border.width: 4; color: "transparent"
                    }
                    Repeater {
                        model: [strip.leftEdge, strip.rightEdge]
                        Rectangle {
                            required property real modelData
                            required property int index
                            objectName: index ? "clipRightHandle" : "clipLeftHandle"
                            x: modelData - (index ? 0 : width); width: 11; y: -4; height: track.height + 8
                            visible: modelData >= 0 && modelData <= track.width
                            border.color: strip.activeFocus && strip.editEnd === (index === 1) ? ui.ink : "transparent"
                            radius: 3; color: ui.accent
                            Rectangle { anchors.centerIn: parent; height: 20; width: 2; color: ui.accentInk }
                        }
                    }
                    Rectangle {
                        x: (playback.position - strip.origin) / strip.span * track.width - 1
                        visible: x >= -1 && x < track.width
                        y: -5; height: parent.height + 10; width: 2; color: "white"
                    }
                    MouseArea {
                        anchors.fill: parent; anchors.margins: -12
                        hoverEnabled: true; preventStealing: true
                        property int action: 0
                        property real down: 0
                        property real initial: 0
                        function hit(x, y) {
                            let a = Math.abs(x - strip.leftEdge + 5), b = Math.abs(x - strip.rightEdge - 5)
                            if (Math.min(a, b) <= 9) return a < b ? 1 : 2
                            return y < 10 && x >= strip.leftEdge && x <= strip.rightEdge ? 3 : 0
                        }
                        function update(x) {
                            let time = strip.origin + Math.max(0, Math.min(1, x / track.width)) * strip.span
                            if (action === 3) clips.moveTo(initial + (x - down) / track.width * strip.span)
                            else if (action) clips.adjust(action === 2, initial + (x - down) / track.width * strip.span)
                            else clips.scrub(time)
                        }
                        cursorShape: {
                            let gesture = pressed ? action : hit(mouseX - 12, mouseY - 12)
                            return gesture === 3 ? Qt.SizeAllCursor : gesture ? Qt.SizeHorCursor : Qt.CrossCursor
                        }
                        onPressed: mouse => {
                            clips.beginTracking()
                            strip.forceActiveFocus()
                            down = mouse.x - 12; action = hit(down, mouse.y - 12)
                            strip.editEnd = action === 2
                            initial = action === 2 ? clips.end : clips.start
                            if (!action) update(down)
                        }
                        onPositionChanged: mouse => { if (pressed) update(mouse.x - 12) }
                        onWheel: wheel => {
                            let delta = wheel.pixelDelta.y || wheel.pixelDelta.x || wheel.angleDelta.y / 4 || wheel.angleDelta.x / 4
                            if (wheel.modifiers & Qt.ControlModifier)
                                strip.zoom(Math.exp(-Math.max(-80, Math.min(80, delta)) * .012), wheel.x / width)
                            else strip.viewport(strip.origin - delta / width * strip.span, strip.span)
                            wheel.accepted = true
                        }
                    }
                }
            }
            Flow {
                width: parent.width; spacing: 14
                Boundary { id: first; trailing: false }
                Boundary { id: last; trailing: true }
                Row {
                    spacing: 5; enabled: drawer.editable
                    Hint { text: qsTr("Select"); anchors.verticalCenter: parent.verticalCenter }
                    SmallButton {
                        objectName: "clipLinePreset"; text: qsTr("Subtitle line"); enabled: clips.hasLine
                        help: qsTr("Select the subtitle line at the playhead, with its text")
                        onClicked: { clips.selectLine(); strip.fit() }
                    }
                    Repeater {
                        model: [10, 20, 60]
                        SmallButton {
                            required property int modelData
                            objectName: "clipLast" + modelData; text: qsTr("Last %1 s").arg(modelData)
                            help: qsTr("Select the %1 seconds before the playhead").arg(modelData)
                            onClicked: { clips.selectLast(modelData); strip.fit() }
                        }
                    }
                    SmallButton {
                        objectName: "clipBookmarksPreset"; text: qsTr("Bookmarks")
                        help: qsTr("Select from the bookmark before the playhead to the one after it")
                        onClicked: { clips.selectBookmarks(); strip.fit() }
                    }
                }
                Hint {
                    visible: form.width >= 720
                    text: Qt.platform.os === "osx" ? qsTr("Scroll to pan · ⌘ scroll to zoom") : qsTr("Scroll to pan · Ctrl scroll to zoom")
                }
            }
            Rectangle { width: parent.width; height: 1; color: ui.border }
            GridLayout {
                width: parent.width; columns: drawer.narrow ? 1 : 3; columnSpacing: 12; rowSpacing: 8
                SettingsField {
                    id: nameField
                    Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.preferredWidth: 150; Layout.preferredHeight: 20
                    enabled: drawer.editable; placeholderText: qsTr("Clip name"); Accessible.name: placeholderText
                    Keys.onEscapePressed: drawer.forceActiveFocus()
                }
                SettingsChoice {
                    id: outputMode; objectName: "clipOutputChoice"
                    label: qsTr("Output"); model: clips.modes
                    Layout.fillWidth: true; Layout.preferredWidth: 280; Layout.preferredHeight: 20
                    enabled: drawer.editable
                }
                Row {
                    spacing: 8
                    Hint { visible: clips.running; text: Math.floor(clips.progress * 100) + "%"; anchors.verticalCenter: parent.verticalCenter }
                    SettingsButton {
                        visible: clips.running; text: qsTr("Cancel export"); onClicked: clips.cancel()
                    }
                    SettingsButton {
                        visible: !!clips.output; text: qsTr("Show exported files"); onClicked: clips.reveal()
                    }
                    SettingsButton {
                        visible: !clips.running && !clips.output; primary: true
                        enabled: drawer.editable && drawer.valid && !!nameField.text.trim()
                        text: qsTr("Choose folder & export…")
                        onClicked: clips.chooseFolder(nameField.text, outputMode.currentIndex, caption.currentIndex)
                    }
                }
            }
            RowLayout {
                width: parent.width; spacing: 12
                SettingsChoice {
                    id: caption; objectName: "clipSubtitleChoice"
                    Layout.fillWidth: true; Layout.preferredWidth: 360; Layout.maximumWidth: drawer.narrow ? Infinity : 360
                    Layout.minimumWidth: 200; Layout.preferredHeight: 20
                    label: qsTr("Subtitles"); model: clips.subtitles
                    enabled: drawer.editable && clips.subtitles.length > 1
                }
                Hint {
                    visible: !drawer.narrow; Layout.fillWidth: true; Layout.minimumWidth: 0
                    text: clips.audioTitle && clips.modes[outputMode.currentIndex] !== qsTr("Video only")
                          ? qsTr("Audio: %1").arg(clips.audioTitle) : ""
                }
                Hint { visible: !drawer.narrow; text: "MP4 · M4A · SRT/ASS" }
            }
            Hint {
                width: parent.width; maximumLineCount: 2; wrapMode: Text.Wrap
                color: clips.error || !drawer.valid ? "#eb5252" : ui.muted
                text: clips.error || (clips.output ? qsTr("Clip exported") :
                    !drawer.valid ? qsTr("Enter valid start and end times within this file.") :
                    qsTr("Drag the handles to trim, the top of the selection to move it, or the pictures to scrub. − / + adjusts one frame."))
            }
        }
    }
    Rectangle {
        visible: !clips.editing && (clips.running || !!clips.output || !!clips.error)
        anchors.bottom: parent.top; width: parent.width; height: 44; color: ui.panel
        RowLayout {
            anchors.fill: parent; anchors.margins: 12; spacing: 8
            Hint {
                Layout.fillWidth: true; Layout.minimumWidth: 0
                text: clips.error || (clips.output ? qsTr("Clip exported") : qsTr("Exporting clip · %1%").arg(Math.floor(clips.progress * 100)))
            }
            SettingsButton { visible: clips.running; text: qsTr("Details"); onClicked: clips.toggle() }
            SettingsButton { visible: !!clips.output; text: qsTr("Show files"); onClicked: clips.reveal() }
            SettingsButton {
                text: clips.running ? qsTr("Cancel") : qsTr("Dismiss")
                onClicked: clips.running ? clips.cancel() : clips.dismiss()
            }
        }
    }
}
