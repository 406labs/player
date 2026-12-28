import QtQuick
import QtQuick.Controls.Basic

// The menu a right click on the picture opens.
Menu {
    id: actions
    required property Item host
    required property KeyNames names
    margins: 6; padding: 6
    width: Math.min(host.width - 2 * margins, names.mac ? 312 : 344)
    height: Math.min(implicitHeight, host.height - 2 * margins)
    dim: false
    component MenuPanel: Rectangle {
        radius: 12; color: ui.dark ? ui.surface(.085) : ui.button
        border.color: ui.track
    }
    background: MenuPanel {}
    readonly property EqualizerPresets presets: EqualizerPresets {}
    component Divider: MenuSeparator {
        horizontalPadding: 8; verticalPadding: 4
        contentItem: Rectangle { implicitHeight: 1; color: ui.dark ? ui.track : ui.border }
    }
    component Command: MenuItem {
        id: command
        required property string glyph
        property string keys: ""
        readonly property bool active: enabled && (highlighted || down)
        horizontalPadding: 9
        // Video adds Aspect ratio and Save screenshot, and audio adds Equalizer. Tighter
        // rows keep the whole menu inside the default window.
        verticalPadding: menu !== actions ? 5 : playback.hasVideo ? 2 : host.hasAudio ? 3 : 5
        hoverEnabled: true
        opacity: enabled ? 1 : .45
        background: Rectangle {
            radius: 6
            color: command.active ? ui.accent : "transparent"
        }
        contentItem: Item {
            implicitHeight: Math.max(18, caption.implicitHeight)
            Glyph {
                width: 17; height: 17; anchors.verticalCenter: parent.verticalCenter
                visible: !command.checkable || command.checked
                symbol: command.glyph; ink: command.active ? ui.accentInk : ui.text
            }
            Text {
                id: caption
                x: 26; width: hint.x - x - (hint.text ? 10 : 0)
                anchors.verticalCenter: parent.verticalCenter
                text: command.text; textFormat: Text.PlainText; wrapMode: Text.Wrap
                font.pixelSize: 13; font.weight: Font.Medium
                color: command.active ? ui.accentInk : ui.text
            }
            Text {
                id: hint
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                text: command.keys; font.pixelSize: 12
                color: command.active ? ui.accentInk : ui.muted
            }
        }
    }

    Command { glyph: "folder"; text: qsTr("Open file…"); keys: names.primary + "O"; onTriggered: playback.chooseFile() }
    Command { glyph: "history"; text: qsTr("Playback history"); keys: names.primaryShift + "H"; onTriggered: playback.showHistory() }
    // Entries that need the full window stay off in picture in picture, as in the menu bar.
    Command {
        objectName: "menuEpisodes"; glyph: "episodes"; text: qsTr("Episodes"); keys: names.primary + "E"
        enabled: !host.compact; onTriggered: host.showEpisodes = !host.showEpisodes
    }
    Command {
        objectName: "menuJump"; glyph: "target"; text: qsTr("Time, chapters and bookmarks…")
        keys: names.primary + "J"; onTriggered: host.jumpToTime()
    }
    component Submenu: Menu {
        required property string glyph
        required property real preferredWidth
        margins: 6; padding: 6; dim: false
        width: Math.min(host.width - 2 * margins, preferredWidth)
        height: Math.min(implicitHeight, host.height - 2 * margins)
        background: MenuPanel {}
        // Qt opens a submenu a moment after the pointer reaches its row. A click opens it sooner but leaves
        // that timer running, which would open it again after Escape. Only a new current row stops the timer.
        onAboutToShow: {
            const menu = parent.menu, row = menu.currentIndex
            menu.currentIndex = -1
            menu.currentIndex = row
        }
    }
    // Each submenu supplies its own row in the playback menu.
    component PlaybackSubmenu: Submenu {
        required property string rowName
        property bool showRow: true
    }
    delegate: Command {
        objectName: subMenu ? subMenu.rowName : ""
        glyph: subMenu ? subMenu.glyph : ""
        visible: !!subMenu && subMenu.showRow
        enabled: visible && subMenu.enabled
        height: visible ? implicitHeight : 0
        palette.windowText: active ? ui.accentInk : ui.text
    }
    PlaybackSubmenu {
        rowName: "menuSpeed"; glyph: "speed"; preferredWidth: 240
        title: qsTr("Playback speed · %1").arg(playback.speedText)
        Command { glyph: "earlier"; text: qsTr("Slower (−1×)"); keys: names.alt + "↓"; onTriggered: playback.adjustSpeed(-1, false) }
        Command { glyph: "later"; text: qsTr("Faster (+1×)"); keys: names.alt + "↑"; onTriggered: playback.adjustSpeed(1, false) }
        Command { glyph: "earlier"; text: qsTr("Slower (−0.1×)"); keys: names.altShift + "↓"; onTriggered: playback.adjustSpeed(-1, true) }
        Command { glyph: "later"; text: qsTr("Faster (+0.1×)"); keys: names.altShift + "↑"; onTriggered: playback.adjustSpeed(1, true) }
        Divider {}
        Command { objectName: "menuNormalSpeed"; glyph: "undo"; text: qsTr("Normal speed (1.000×)"); keys: names.resetSpeedKeys; onTriggered: playback.speed = 1 }
    }
    PlaybackSubmenu {
        rowName: "menuAspect"; glyph: "video"; preferredWidth: 150
        title: qsTr("Aspect ratio")
        showRow: playback.hasVideo
        Repeater {
            model: playback.aspectRatios
            Command {
                required property int index
                required property string modelData
                objectName: "menuAspect_" + index
                text: modelData; glyph: "tick"; indicator: null
                checkable: true; autoExclusive: true
                checked: playback.aspectIndex === index
                onTriggered: playback.chooseAspect(index)
            }
        }
    }
    PlaybackSubmenu {
        rowName: "menuEqualizer"; glyph: "sliders"; preferredWidth: 312
        title: qsTr("Equalizer")
        showRow: host.hasAudio
        Repeater {
            model: actions.presets.choices
            Command {
                id: preset
                required property var modelData
                objectName: "menuPreset_" + modelData.key
                text: modelData.key === "custom" ? qsTr("Custom…") : modelData.name
                Accessible.description: modelData.description
                glyph: "tick"; indicator: null
                checkable: true; autoExclusive: true
                checked: prefs.equalizer === modelData.key
                verticalPadding: host.height < 260 ? 1 : 7
                contentItem: Item {
                    implicitHeight: titleText.implicitHeight + detail.implicitHeight
                    Glyph {
                        width: 17; height: 17
                        visible: preset.checked
                        symbol: preset.glyph; ink: titleText.color
                    }
                    Text {
                        id: titleText
                        x: 24; width: parent.width - x
                        text: preset.text; textFormat: Text.PlainText
                        font.pixelSize: 13; font.weight: Font.DemiBold
                        color: preset.active ? ui.accentInk : ui.text
                    }
                    Text {
                        id: detail
                        objectName: "presetDescription"
                        x: titleText.x; y: titleText.implicitHeight; width: titleText.width
                        text: preset.modelData.description
                        textFormat: Text.PlainText; wrapMode: Text.Wrap
                        font.pixelSize: 12
                        color: preset.active ? ui.accentInk : ui.muted
                    }
                }
                onTriggered: {
                    prefs.equalizer = modelData.key
                    if (modelData.key === "custom") host.openEqualizer()
                }
            }
        }
    }
    PlaybackSubmenu {
        rowName: "menuSubtitles"; glyph: "cc"; preferredWidth: names.mac ? 268 : 304
        title: qsTr("Subtitles")
        Command {
            objectName: "menuOpenSubtitle"; glyph: "folder"; text: qsTr("Open subtitle file…")
            keys: names.primaryShift + "O"; onTriggered: playback.chooseSubtitles()
        }
        Command {
            objectName: "menuFindSubtitles"; glyph: "search"; text: qsTr("Find subtitles online…")
            keys: names.primaryShift + "D"; onTriggered: host.openDownloads()
        }
        Command {
            objectName: "menuCreate"; glyph: "cc"; text: qsTr("Create subtitles…")
            visible: playback.hasVideo; enabled: visible; height: visible ? implicitHeight : 0
            onTriggered: host.openCreation()
        }
        Divider {}
        Command {
            visible: host.transcriptEnabled; enabled: visible && !host.compact; height: visible ? implicitHeight : 0
            glyph: "history"; text: qsTr("Subtitle timing…"); keys: names.primaryAlt + "S"; onTriggered: host.openSync(false)
        }
        Command {
            objectName: "menuVisualSync"; glyph: "audio"; text: qsTr("Subtitle and audio sync…"); keys: names.primary + "S"
            enabled: !host.compact; onTriggered: host.openSync(true)
        }
    }
    PlaybackSubmenu {
        rowName: "menuSleep"; glyph: "sleep"; preferredWidth: 270
        title: sleepTimer.remaining ? qsTr("Sleep timer · %1").arg(sleepTimer.remaining) : qsTr("Sleep timer")
        Repeater {
            model: sleepTimer.options
            Command {
                required property int index
                required property string modelData
                objectName: "menuSleep_" + index
                readonly property bool chosen: sleepTimer.choice === index
                // The chosen option shows what is left, and keeps up while the menu is open.
                text: chosen && sleepTimer.remaining ? modelData + " · " + sleepTimer.remaining : modelData
                glyph: "tick"; indicator: null
                checkable: true; autoExclusive: true
                checked: chosen
                onTriggered: {
                    sleepTimer.choose(index)
                    // A click sets checked itself, which would end the binding.
                    checked = Qt.binding(() => chosen)
                }
            }
        }
    }
    // After the submenus, so their rows stay in view in a small window.
    Command {
        objectName: "menuLoop"; glyph: "loop"; keys: "L"
        text: abLoop.looping ? qsTr("Clear loop") : abLoop.pending ? qsTr("Mark loop end") : qsTr("Mark loop start")
        enabled: !clips.editing; onTriggered: abLoop.cycle()
    }
    Divider {}
    Command {
        glyph: "previous"; text: (segments.dismissed & 1) ? qsTr("Restore intro") : qsTr("Dismiss intro")
        onTriggered: segments.toggle(1)
    }
    // Only the break that plays can be dismissed, because an episode can have several.
    Command {
        objectName: "menuBreaks"
        readonly property bool restores: segments.active !== 4 && (segments.dismissed & 4)
        visible: segments.hasBreaks; height: visible ? implicitHeight : 0
        enabled: visible && (restores || segments.active === 4)
        glyph: "pause"; text: restores ? qsTr("Restore breaks") : qsTr("Dismiss break")
        onTriggered: segments.toggle(4)
    }
    Command {
        glyph: "next"; text: (segments.dismissed & 2) ? qsTr("Restore outro") : qsTr("Dismiss outro")
        onTriggered: segments.toggle(2)
    }
    Divider {}
    Command {
        objectName: "menuScreenshot"
        visible: playback.hasVideo; enabled: visible; height: visible ? implicitHeight : 0
        glyph: "camera"; text: qsTr("Save screenshot"); keys: "C"
        onTriggered: host.saveScreenshot()
    }
    // Each range exports straight to the clips folder in the format chosen beside it.
    component ClipPreset: Submenu {
        id: range
        required property string range
        property bool available: clips.canExport && !clips.running
        preferredWidth: 280
        Repeater {
            model: clips.formats
            Command {
                required property var modelData
                objectName: "menuClip_" + range.range + "_" + modelData.mode
                glyph: modelData.mode === 2 ? "audio" : modelData.mode === 3 ? "export" : "video"
                text: modelData.title
                onTriggered: host.quickClip(range.range, modelData.mode)
            }
        }
    }
    PlaybackSubmenu {
        rowName: "menuClip"; glyph: "scissors"; preferredWidth: 260
        title: qsTr("Export clip")
        enabled: !host.compact && (clips.canExport || clips.editing)
        delegate: Command {
            glyph: subMenu ? subMenu.glyph : ""
            objectName: subMenu ? "menuClip_" + subMenu.range : ""
            enabled: !!subMenu && subMenu.available
            palette.windowText: active ? ui.accentInk : ui.text
        }
        ClipPreset { range: "line"; glyph: "cc"; title: qsTr("Current subtitle line") }
        ClipPreset { range: "last10"; glyph: "history"; title: qsTr("Last 10 seconds") }
        ClipPreset { range: "last20"; glyph: "history"; title: qsTr("Last 20 seconds") }
        ClipPreset { range: "last60"; glyph: "history"; title: qsTr("Last 60 seconds") }
        ClipPreset {
            range: "bookmarks"; glyph: "bookmark"; title: qsTr("Between bookmarks")
            available: clips.canUseBookmarks
        }
        Divider {}
        Command {
            objectName: "menuClipCustom"
            glyph: "scissors"; text: clips.editing ? qsTr("Close clip editor") : qsTr("Custom…")
            keys: names.primaryAlt + "E"; enabled: clips.canExport || clips.editing; onTriggered: clips.toggle()
        }
    }
    Command { glyph: "markStart"; text: qsTr("Mark clip start"); keys: names.alt + "["; enabled: !host.compact && clips.canExport; onTriggered: clips.markStart() }
    Command { glyph: "markEnd"; text: qsTr("Mark clip end"); keys: names.alt + "]"; enabled: !host.compact && clips.canExport; onTriggered: clips.markEnd() }
    Divider {}
    Command { glyph: "sliders"; text: qsTr("Settings…"); keys: names.primary + ","; onTriggered: host.openSettings() }
    Command { objectName: "menuHelp"; glyph: "keyboard"; text: qsTr("Keyboard shortcuts"); keys: names.primary + "/"; onTriggered: host.openShortcuts() }
}
