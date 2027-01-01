import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Rectangle {
    id: home
    objectName: "historyHome"
    function showDetails(path) { details.load().show(path) }
    required property color accent
    required property bool canAnnounce
    required property string checkStatus
    // A file Player can open is being dragged over the window.
    property bool dragging: false
    // Says which file is opening, once that takes long.
    required property string opening
    // The model knows before the rows load, so opening a full History never flashes the empty one.
    readonly property bool empty: visible && historyModel.empty
    function takeFocus() { emptyScreen.item ? emptyScreen.item.takeFocus() : search.forceActiveFocus() }
    // The start screen covers everything until its logo comes to this one. The cards rise a little as they appear.
    readonly property alias logo: brand
    property bool arriving: false
    property real rise: 0
    signal playFile(string path)
    signal settingsRequested()
    signal updatesRequested()
    signal queueRequested()
    signal createRequested(var files)
    color: ui.background
    readonly property bool editing: visible && search.activeFocus
    readonly property bool modalOpen: details.shown || options.visible || confirm.shown || unavailable.shown || mismatch.shown
    readonly property bool narrow: width < 600
    readonly property bool compact: height < 400
    readonly property int inset: Math.max(narrow ? 12 : 32, (width - 960) / 2)
    readonly property var groups: visible ? historyModel.groups : []
    readonly property bool mixed: groups.some(group => group.audio) && groups.some(group => !group.audio)
    property int mediaFilter: 0
    onMixedChanged: if (!mixed) mediaFilter = 0
    readonly property string clearLabel: mediaFilter === 2 ? qsTr("Clear audio history")
        : mediaFilter === 1 ? qsTr("Clear video history") : qsTr("Clear all history")
    readonly property bool filtering: !!search.text.trim()
    readonly property var named: groups.filter(group => mediaFilter === 0 || group.audio === (mediaFilter === 2)).map(group => ({
        group: group,
        rows: filtering ? group.history.filter(entry => historyModel.matches(
            [entry.name, entry.show, entry.title, entry.artist, group.displayFolder, entry.chapter].join(" "), search.text)) : group.history
    })).filter(match => match.rows.length)
    // What was said in the videos comes after the names, by show. A show that has both stays in one place.
    readonly property var spoken: filtering && mediaFilter !== 2 ? historyLines.groups : []
    readonly property var results: {
        if (!spoken.length) return named
        const linesOf = group => group.audio ? null : spoken.find(lines => lines.folder === group.folder) ?? null
        const others = groups.filter(group => linesOf(group) && !named.some(match => match.group === group))
        return named.map(match => ({ group: match.group, rows: match.rows, lines: linesOf(match.group) }))
            .concat(others.map((group, index) => ({ group: group, rows: [], lines: linesOf(group), heads: !index && named.length > 0 })))
    }
    onGroupsChanged: if (visible) historyLines.setCards(groups)
    Binding { target: historyLines; property: "query"; value: search.text }
    Binding { target: historyLines; property: "active"; value: home.visible && home.filtering }
    // Someone who types the name of a show doesn't want all files read.
    Binding { target: historyLines; property: "mayRead"; value: home.named.length === 0 }
    // Coming back from a line, the search is as it was.
    property bool returning: false
    property real leftAt: 0
    function lookUp(path, time) {
        leftAt = cards.contentY
        playback.lookUp(path, time)
    }
    readonly property int count: groups.reduce((total, group) => total + group.history.length, 0)
    readonly property int matches: named.reduce((total, match) => total + match.rows.length, 0)
    function showOptions(entry) {
        options.entry = entry
        options.open()
        bookmarks.positionViewAtBeginning()
    }
    function nextFile(group) {
        const rev = tvmaze.revision
        if (group.audio || !tvmaze.options.order || !group.watched || !group.available) return group.next
        const index = tvmaze.adjacent(group.path, group.filenames, 1)
        return index >= 0 ? group.folder + "/" + group.filenames[index] : ""
    }
    // What a card continues with: its file, or the next one once that is finished.
    function continuation(group) { return group.watched && nextFile(group) || group.path }
    readonly property var lastGroup: groups.find(group => !group.audio) ?? null
    // The last video, or empty when its card can't continue. It stays while its folder is read, which
    // also happens whenever a video closes. Player would lose its place as the app that played last.
    readonly property string lastVideo: lastGroup && (lastGroup.loading || lastGroup.available && !lastGroup.place) ? continuation(lastGroup) : ""
    onVisibleChanged: {
        historyModel.setWatching(visible)
        if (visible) {
            if (!returning) search.clear()
            cards.toTop()
            takeFocus()
            if (returning) Qt.callLater(() => { page.forceLayout(); cards.contentY = Math.max(0, Math.min(home.leftAt, cards.contentHeight - cards.height)) })
            returning = false
        } else {
            // A hidden field would still take Space and the arrows from the player.
            search.focus = false
            details.close()
            options.close()
            confirm.close()
        }
    }
    Component.onCompleted: {
        historyModel.setWatching(visible)
        if (visible) takeFocus()
    }
    Connections {
        target: historyModel
        function onRevealFailed() { unavailable.open() }
        function onRelocateFailed(folder, file) {
            const dialog = mismatch.load()
            dialog.folder = folder
            dialog.file = file
            dialog.open()
        }
    }
    Connections {
        target: tvmaze
        function onSettingsChanged() { historyModel.setNeedsProgress(tvmaze.needsProgress) }
    }
    Shortcut {
        sequences: [StandardKey.Find]
        enabled: home.visible && home.count > 0 && !home.modalOpen
        onActivated: { cards.toTop(); search.forceActiveFocus(); search.selectAll() }
    }
    component Offer: Rectangle {
        id: offer
        property bool compact: false
        property string title
        property string detail
        property string acceptText
        property bool acceptEnabled: true
        signal accepted()
        signal later()
        signal never()
        Layout.fillWidth: true
        implicitHeight: prompt.implicitHeight + 24
        radius: compact ? 8 : 14
        color: ui.panel; border.color: ui.border
        GridLayout {
            id: prompt
            x: 14; y: 12; width: parent.width - 28
            columns: width < 650 ? 1 : 2
            columnSpacing: 12; rowSpacing: 8
            Column {
                Layout.fillWidth: true; Layout.minimumWidth: 0; spacing: 4
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: offer.title
                    font.pixelSize: 14; font.weight: Font.DemiBold; color: ui.text
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: offer.detail
                    font.pixelSize: 12; color: ui.muted
                }
            }
            Flow {
                Layout.preferredWidth: Math.min(prompt.width, acceptButton.width + laterButton.width + neverButton.width + 2 * spacing)
                spacing: 6
                Action {
                    id: acceptButton; primary: true; text: offer.acceptText
                    enabled: offer.acceptEnabled
                    onClicked: offer.accepted()
                }
                Action { id: laterButton; text: qsTr("Not now"); onClicked: offer.later() }
                Action { id: neverButton; plain: true; text: qsTr("Don’t ask again"); onClicked: offer.never() }
            }
        }
    }
    component Action: Button {
        id: button
        property bool primary: false
        property color fill: home.accent
        property string glyph: ""
        property string hint: ""
        property string trailing: ""
        property bool plain: false
        property bool destructive: false
        readonly property color warningInk: ui.background.hslLightness < 0.5 ? "#ff7773" : "#b42321"
        property color foreground: destructive ? warningInk : primary ? ui.accentInk : ui.text
        property bool iconOnly: !text.length
        implicitWidth: iconOnly ? 28 : implicitContentWidth + 2 * horizontalPadding
        implicitHeight: iconOnly ? 28 : 32
        horizontalPadding: iconOnly ? 6 : primary ? 13 : 10
        verticalPadding: 0
        opacity: enabled ? 1 : .55
        Accessible.name: hint || text
        ToolTip.visible: hovered && !!hint; ToolTip.text: hint; ToolTip.delay: 500
        background: Rectangle {
            radius: button.iconOnly ? 6 : 8
            color: button.primary ? button.fill : button.hovered ? ui.field
                : button.iconOnly && !button.plain ? ui.surface(.045) : "transparent"
            border.color: button.visualFocus ? ui.ink : button.primary || button.plain ? "transparent"
                : button.iconOnly ? ui.border : ui.track
        }
        contentItem: RowLayout {
            spacing: 6
            HistoryGlyph {
                visible: !!button.glyph
                Layout.preferredWidth: button.iconOnly ? 16 : 14; Layout.preferredHeight: button.iconOnly ? 16 : 14
                symbol: button.glyph; ink: button.destructive || button.primary ? button.foreground : ui.muted
            }
            Text {
                visible: !button.iconOnly
                Layout.fillWidth: true; Layout.minimumWidth: 0
                text: button.text; textFormat: Text.PlainText
                font.pixelSize: 12; font.weight: Font.DemiBold
                color: button.foreground; elide: Text.ElideRight
            }
            HistoryGlyph {
                visible: !!button.trailing
                Layout.preferredHeight: 12; Layout.preferredWidth: 12
                symbol: button.trailing; ink: ui.text
            }
            Text {
                visible: button.objectName === "historyOpen" && !home.narrow
                leftPadding: 8; text: Qt.platform.os === "osx" ? "⌘O" : "Ctrl+O"
                color: button.foreground; opacity: .65; font.pixelSize: 12; font.weight: Font.DemiBold
            }
        }
    }
    HistoryUpdate {
        id: notice
        anchors.top: bar.bottom
        width: home.width; barHeight: bar.height; compact: home.compact
        // Reuse the heading's space so the search field and files don't jump.
        height: !visible ? 0 : pinnedTitle.visible ? page.headerPadding + titleRow.implicitHeight + heading.spacing : implicitHeight
        canAnnounce: home.canAnnounce && !home.arriving
        onReview: home.updatesRequested()
    }
    Item {
        id: bar
        width: parent.width; height: home.compact ? 44 : 56
        readonly property bool bright: notice.highlighting && notice.sweep > .9
        readonly property bool brandBright: notice.highlighting && notice.sweep > .08
        readonly property color inverseInk: ui.accentInk.hslLightness > .5 ? "black" : "white"
        Rectangle { visible: !notice.visible; width: parent.width; height: 1; y: parent.height - 1; color: ui.border }
        RowLayout {
            anchors.fill: parent; anchors.leftMargin: 16; anchors.rightMargin: 14; spacing: 12
            Rectangle {
                id: brand
                implicitWidth: 23; implicitHeight: 18; radius: 3
                color: bar.brandBright ? ui.accentInk : home.accent
                HistoryGlyph {
                    width: 11; height: 11; anchors.centerIn: parent
                    symbol: "play"; ink: bar.brandBright ? home.accent : ui.background
                }
            }
            Text {
                visible: home.width >= 480 || (!notice.highlighting && !home.checkStatus)
                text: qsTr("Player")
                font.pixelSize: 13; font.bold: true; color: bar.brandBright ? ui.accentInk : ui.text
            }
            Item {
                id: statusSpace
                Layout.fillWidth: true; Layout.fillHeight: true
                function centeredX(w) {
                    return Math.max(0, Math.min(width - w, (bar.width - w) / 2 - x - 16))
                }
                RowLayout {
                    id: checking
                    visible: !!home.checkStatus && !notice.highlighting
                    spacing: 7
                    width: Math.min(implicitWidth, parent.width)
                    x: statusSpace.centeredX(width)
                    anchors.verticalCenter: parent.verticalCenter
                    HistoryGlyph {
                        Layout.preferredWidth: 14; Layout.preferredHeight: 14
                        symbol: "checking"
                        RotationAnimator on rotation {
                            running: checking.visible && !notice.reducedMotion
                            from: 0; to: 360; duration: 1000; loops: Animation.Infinite
                        }
                    }
                    Text {
                        objectName: "historyUpdateCheckLabel"
                        Layout.fillWidth: true; Layout.minimumWidth: 0
                        text: home.width < 420 ? qsTr("Checking…") : home.checkStatus
                        elide: Text.ElideRight
                        color: ui.surface(.7); font.pixelSize: 12
                        Accessible.name: home.checkStatus
                    }
                }
                Action {
                    objectName: "updateAnnouncement"
                    visible: notice.highlighting && notice.sweep > .65
                    width: Math.min(implicitWidth, parent.width)
                    x: statusSpace.centeredX(width)
                    anchors.verticalCenter: parent.verticalCenter
                    primary: true; fill: "transparent"; horizontalPadding: 0
                    glyph: home.width < 420 ? "" : "update"
                    text: home.width < 420 ? qsTr("Update available")
                        : qsTr("Player %1 is here").arg(updater.available) + "  →"
                    onClicked: home.updatesRequested()
                }
                // An update comes first, but only for a moment.
                Action {
                    objectName: "historyQueue"
                    visible: subtitleQueue.videos.length > 0 && !home.checkStatus && !notice.highlighting
                    width: Math.min(implicitWidth, parent.width)
                    x: statusSpace.centeredX(width)
                    anchors.verticalCenter: parent.verticalCenter
                    plain: true
                    text: home.width < 480 ? subtitleQueue.summary
                        : (subtitleQueue.paused ? qsTr("Subtitles paused · %1") : subtitleQueue.active ? qsTr("Creating subtitles · %1") : qsTr("Subtitles · %1"))
                              .arg(subtitleQueue.summary)
                    Accessible.description: subtitleQueue.paused || subtitleQueue.timeLeft || subtitleQueue.outcome
                    onClicked: home.queueRequested()
                }
            }
            Action {
                objectName: "historySettings"
                plain: true; hint: qsTr("Settings")
                contentItem: Glyph { symbol: "sliders"; ink: bar.bright && !parent.hovered ? ui.accentInk : ui.muted }
                onClicked: home.settingsRequested()
            }
            Action {
                objectName: "historyOpen"
                // The empty screen has this button itself.
                visible: !home.empty
                primary: true; glyph: "plus"; text: qsTr("Open file")
                fill: bar.bright ? ui.accentInk : home.accent
                foreground: bar.bright ? bar.inverseInk : ui.accentInk
                onClicked: playback.chooseFile()
            }
        }
    }
    // Share the notice row on wide windows. Only the card stays pinned on smaller ones.
    Item {
        id: pinnedTitle
        visible: notice.visible && !home.narrow && !home.compact && home.count > 0
        x: home.inset; y: notice.y + page.headerPadding
        width: home.width - 2 * x; height: titleRow.implicitHeight
    }
    Flickable {
        id: cards
        objectName: "historyList"
        visible: !historyModel.empty
        // The list ends above this notice, which can stay for long.
        anchors { top: notice.bottom; bottom: opening.visible ? opening.top : parent.bottom; left: parent.left; right: parent.right }
        anchors.bottomMargin: opening.visible ? 8 : 0
        clip: true; contentWidth: width; contentHeight: page.height
        transform: Translate { y: home.rise }
        flickableDirection: Flickable.VerticalFlick
        ScrollBar.vertical: ScrollBar { width: 7 }
        function toTop() { cancelFlick(); contentY = 0 }

        // The history is capped at 50 entries. Each keeps its own place and height here,
        // but only the cards near the viewport are loaded.
        Column {
            id: page
            width: cards.width
            readonly property int headerPadding: home.compact ? 6 : home.narrow ? 16 : 32
            topPadding: notice.visible ? 0 : headerPadding
            bottomPadding: 32
            spacing: 16
            Item {
                width: page.width
                height: heading.implicitHeight + heading.spacing - page.spacing
                ColumnLayout {
                    id: heading
                    x: home.inset; width: parent.width - 2 * x
                    spacing: home.compact ? 8 : home.narrow ? 16 : 28
                    Offer {
                        objectName: "appMenuOffer"
                        visible: appMenu.offered
                        compact: home.compact
                        title: qsTr("Add Player to your app menu?")
                        detail: qsTr("You can then open it like any other app and choose it for your files.")
                        acceptText: qsTr("Add to menu")
                        onAccepted: appMenu.install()
                        onLater: appMenu.dismiss(false)
                        onNever: appMenu.dismiss(true)
                    }
                    Offer {
                        objectName: "defaultPlayerOffer"
                        // One question at a time.
                        visible: defaultPlayer.offered && !appMenu.offered
                        // A launch into a file can pass through History before playback starts.
                        Timer {
                            interval: 500; running: parent.visible
                            onTriggered: defaultPlayer.shown()
                        }
                        onVisibleChanged: if (!visible) defaultPlayer.hidden()
                        compact: home.compact
                        title: qsTr("Make Player your default for videos?")
                        detail: qsTr("MP4, MKV, MOV, WebM and AVI")
                        acceptText: qsTr("Make default")
                        acceptEnabled: defaultPlayer.canChange
                        onAccepted: defaultPlayer.makeDefault()
                        onLater: defaultPlayer.dismiss(false)
                        onNever: defaultPlayer.dismiss(true)
                    }
                    Item {
                        id: titleSlot
                        visible: home.count > 0 && !home.compact && !pinnedTitle.visible
                        Layout.fillWidth: true; implicitHeight: titleRow.implicitHeight
                    }
                    RowLayout {
                        id: titleRow
                        parent: pinnedTitle.visible ? pinnedTitle : titleSlot
                        width: parent.width; anchors.verticalCenter: parent.verticalCenter; spacing: 10
                        Text {
                            id: titleLabel
                            text: qsTr("History"); color: ui.text
                            font.pixelSize: home.narrow ? 23 : 28; font.weight: Font.DemiBold
                        }
                        Text {
                            objectName: "historyCount"
                            Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.alignment: Qt.AlignBottom; Layout.bottomMargin: 4
                            Layout.maximumWidth: pinnedTitle.visible ? Math.max(0, notice.cardLeft - home.inset - titleLabel.implicitWidth - 20) : Infinity
                            text: home.filtering && !home.matches && home.mediaFilter !== 2 && historyLines.summary ? historyLines.summary
                                : home.filtering || home.mediaFilter ? [qsTr("%1 of %2 files").arg(home.matches).arg(home.count),
                                    home.spoken.length || historyLines.reading ? historyLines.summary : ""].filter(Boolean).join("  ·  ")
                                : home.count === 1 ? qsTr("1 file") : qsTr("%1 files").arg(home.count)
                            color: ui.muted; font.pixelSize: 12; elide: Text.ElideRight
                        }
                        Item { visible: pinnedTitle.visible; Layout.fillWidth: true }
                        Action {
                            objectName: "clearHistory"; glyph: "trash"; hint: home.clearLabel
                            onClicked: confirm.open()
                        }
                    }
                    GridLayout {
                        visible: home.count > 0
                        Layout.fillWidth: true
                        columns: (home.narrow ? 1 : 2) + (home.compact ? 1 : 0)
                        columnSpacing: 12; rowSpacing: 10
                        TextField {
                            id: search
                            objectName: "historySearch"
                            Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.preferredHeight: home.compact ? 30 : 38
                            leftPadding: 34; rightPadding: 32; font.pixelSize: 13
                            placeholderText: home.narrow ? qsTr("Search history") : qsTr("Search history and lines · words in any order")
                            Accessible.name: qsTr("Search history")
                            color: ui.text; placeholderTextColor: ui.surface(.35)
                            selectionColor: home.accent; selectedTextColor: ui.accentInk
                            background: Rectangle {
                                color: ui.surface(.05); radius: 8
                                HistoryGlyph { x: 11; anchors.verticalCenter: parent.verticalCenter; symbol: "search" }
                            }
                            Action {
                                anchors { right: parent.right; rightMargin: 4; verticalCenter: parent.verticalCenter }
                                visible: !!search.text; plain: true; glyph: "close"; hint: qsTr("Clear search")
                                onClicked: { search.clear(); search.forceActiveFocus() }
                            }
                            cursorDelegate: Rectangle { width: 2; color: home.accent; visible: search.activeFocus && search.cursorVisible }
                            Keys.onEscapePressed: { clear(); focus = home.arriving }
                            // What someone types blindly is for here. Nothing opens or moves on before they see it.
                            Keys.onPressed: event => event.accepted = home.arriving && [Qt.Key_Return, Qt.Key_Enter, Qt.Key_Tab, Qt.Key_Backtab].includes(event.key)
                            // Says how it went once, when nothing more is coming.
                            readonly property string outcome: activeFocus && home.filtering && home.mediaFilter !== 2 && !historyLines.working ? historyLines.summary : ""
                            onOutcomeChanged: if (outcome && Accessible.announce) Accessible.announce(outcome)
                            // Without a name like that, the first line is what was meant.
                            onAccepted: {
                                const first = home.matches ? null : home.spoken[0]
                                if (first && !first.away) home.lookUp(first.lines[0].path, first.lines[0].time)
                            }
                            onTextChanged: { historyModel.collapseAll(); cards.toTop() }
                        }
                        Action {
                            visible: home.compact; glyph: "trash"; hint: home.clearLabel
                            onClicked: confirm.open()
                        }
                        SettingsSegments {
                            objectName: "historyFilters"
                            visible: home.mixed
                            Layout.alignment: Qt.AlignHCenter
                            Layout.columnSpan: home.compact && home.narrow ? 2 : 1
                            label: qsTr("Filter history")
                            options: [qsTr("All"), qsTr("Videos"), qsTr("Audio")]
                            current: home.mediaFilter
                            onChosen: index => {
                                home.mediaFilter = index
                                historyModel.collapseAll()
                                cards.toTop()
                            }
                        }
                    }
                    // What wasn't searched, and a way to do it.
                    Flow {
                        id: rest
                        readonly property int unread: home.filtering && home.mediaFilter !== 2 && historyLines.searching && !historyLines.reading ? historyLines.unread : 0
                        readonly property string note: home.filtering && home.mediaFilter !== 2 && (!home.matches || home.spoken.length) ? [historyLines.awayNote, historyLines.unreadNote].filter(Boolean).join("\n") : ""
                        visible: unread > 0 || !!note
                        Layout.fillWidth: true; Layout.topMargin: home.compact ? 0 : -8
                        spacing: 10
                        Action {
                            objectName: "historySearchRest"
                            visible: rest.unread > 0; glyph: "search"
                            text: rest.unread === 1 ? qsTr("Search dialogue in 1 episode") : qsTr("Search dialogue in %1 episodes").arg(rest.unread)
                            onClicked: { historyLines.readAll(); search.forceActiveFocus() }
                        }
                        Text {
                            objectName: "historySearchNote"
                            visible: !!text; text: rest.note; textFormat: Text.PlainText
                            width: Math.min(implicitWidth, rest.width); topPadding: 8; wrapMode: Text.Wrap
                            color: ui.muted; font.pixelSize: 12
                        }
                    }
                    Column {
                        Layout.fillWidth: true; visible: home.results.length === 0 && !(home.filtering && historyLines.working); spacing: 8
                        Text {
                            width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                            text: historyLines.searching && !historyLines.unread && home.mediaFilter !== 2 ? qsTr("No matching files or lines") : qsTr("No matching files")
                            color: ui.text; font.pixelSize: 16; font.weight: Font.Medium
                        }
                        Text {
                            visible: !home.compact
                            width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                            text: qsTr("Try fewer words or a different filename or folder.")
                            color: ui.muted; font.pixelSize: 13
                        }
                        Text {
                            objectName: "historySearchWordless"
                            visible: !!text; textFormat: Text.PlainText
                            width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                            text: home.filtering && home.mediaFilter !== 2 && !historyLines.unread ? historyLines.wordlessNote : ""
                            color: ui.muted; font.pixelSize: 13
                        }
                        Action {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: qsTr("Clear search"); onClicked: { search.clear(); search.forceActiveFocus() }
                        }
                    }
                }
            }
            Repeater {
                id: cardSlots
                objectName: "historyCards"
                model: home.results.length
                delegate: CardSlot {}
            }
        }
    }
    Loader {
        id: emptyScreen
        anchors { top: cards.top; bottom: parent.bottom; left: parent.left; right: parent.right }
        active: home.empty
        sourceComponent: EmptyHistory {
            dragging: home.dragging
            reserved: opening.visible ? home.height - opening.y : removal.visible ? home.height - removal.y : 0
            onOpenRequested: playback.chooseFile()
        }
        onLoaded: if (!home.modalOpen) item.takeFocus()
        onActiveChanged: if (!active && home.visible && !home.modalOpen) search.forceActiveFocus()
    }
    // A closing dialog gives the keys back to an item that may be gone with the last entry.
    onModalOpenChanged: if (!modalOpen && emptyScreen.item) emptyScreen.item.takeFocus()
    // Known card heights, by everything that decides them. Another width wraps every text again.
    property var cardHeights: ({})
    onWidthChanged: cardHeights = ({})
    property real usualCardHeight: 190
    // The card that has the keyboard, or -1. It stays the same while another window has it.
    property int focusedCard: -1
    readonly property Item focusItem: Window.activeFocusItem
    onFocusItemChanged: {
        if (!focusItem) return
        let item = focusItem
        while (item && item.parent !== page) item = item.parent
        focusedCard = item?.index ?? -1
    }
    // Learn the heights of the other cards one by one, so scrolling to them doesn't move the list.
    Timer {
        interval: 16; repeat: true
        running: !cards.moving && next() >= 0
        function next() {
            for (let i = 0; i < cardSlots.count; ++i) if (cardSlots.itemAt(i)?.guessed) return i
            return -1
        }
        onTriggered: cardSlots.itemAt(next())?.measure()
    }
    component CardSlot: Item {
        id: slot
        required property int index
        readonly property var modelData: home.results[index]
        readonly property var group: modelData.group
        readonly property var tv: {
            const rev = tvmaze.revision
            return !group.audio && tvmaze.enabled ? tvmaze.metadata(group.path, group.filenames, group.finished) : ({})
        }
        property Item card: null
        property real space: home.usualCardHeight
        property bool guessed: true
        x: home.inset; width: cards.width - 2 * home.inset
        // The first show that is only here for its lines has a heading above it.
        readonly property int head: modelData.heads ? 34 : 0
        height: head + (card ? card.height : space)
        Text {
            visible: slot.head > 0
            y: 6; text: qsTr("Lines"); color: ui.text; font.pixelSize: 16; font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading; Accessible.name: text
        }
        // Tab goes on to the next card, or around to the first or last. A screen reader can go to any of them.
        readonly property bool wanted: index === 0 || index === cardSlots.count - 1 || shell.screenReader
            || home.focusedCard >= 0 && Math.abs(index - home.focusedCard) <= 1
            || y > 0 && y + space > cards.contentY - 240 && y < cards.contentY + cards.height + 240
        readonly property string shape: JSON.stringify([width, home.narrow, tvmaze.options.posters, tv, group.audio, group.title,
            group.show, group.artist, group.format, group.episodeLabel, group.chapter, group.duration > 0, group.place, group.placeText,
            group.expanded ? group.files.length : -1, home.filtering ? modelData.rows.length : 0, group.history.length,
            modelData.lines ? [modelData.lines.lines.map(line => line.spoken), modelData.lines.more, modelData.lines.wordlessNote] : 0])
        onWantedChanged: if (wanted) load(); else Qt.callLater(slot.unload)
        onShapeChanged: recall()
        Component.onCompleted: { recall(); if (wanted) load() }
        // Calls that were put off can still arrive after the list has changed.
        property bool gone: false
        Component.onDestruction: gone = true
        function recall() {
            const known = home.cardHeights[shape]
            guessed = !card && known === undefined
            if (known !== undefined) space = known
        }
        // Returns how far off the space was.
        function create() {
            card = cardDelegate.createObject(slot, {slot: slot})
            card.layOut()
            return card.height - space
        }
        function load() {
            if (card) return
            const change = create()
            if (guessed) Qt.callLater(slot.keepPlace, change)
        }
        function unload() {
            if (!card || wanted || gone) return
            remember()
            card.destroy()
            card = null
        }
        function remember() {
            if (!card || gone) return
            card.layOut()
            home.cardHeights[shape] = space = card.height
            home.usualCardHeight = card.summaryHeight
            guessed = false
        }
        function measure() {
            if (card) return remember()
            const change = create()
            unload()
            keepPlace(change)
        }
        // A card above the viewport that turns out taller or shorter doesn't move what's on screen.
        function keepPlace(change) {
            if (!change || gone || y + height - change > cards.contentY) return
            page.forceLayout()
            cards.contentY += change
        }
    }
    Component {
        id: cardDelegate
        Rectangle {
            id: card
            required property CardSlot slot
            readonly property var modelData: slot.modelData
            readonly property var group: slot.group
            readonly property bool multipleTracks: group.audio && group.history.length > 1
            readonly property var tv: slot.tv
            readonly property bool hasNext: group.watched && !!home.nextFile(group)
            readonly property int paddingX: home.narrow ? 13 : 22
            readonly property int paddingY: home.narrow ? 12 : 17
            readonly property int summaryHeight: Math.max(body.implicitHeight, group.audio ? art.width : 0) + 2 * paddingY
            y: slot.head; width: slot.width
            height: summaryHeight + (fileList.visible ? fileList.height : 0) + (lineList.visible ? lineList.height : 0)
            onHeightChanged: if (!slot.gone) Qt.callLater(slot.remember)
            function layOut() { body.ensurePolished() }
            radius: 16; color: ui.surface(.035)
            // Cards start at y = 0 until the column places them below the header.
            readonly property bool nearby: home.visible && slot.y > 0 && slot.y + summaryHeight > cards.contentY - 240
                && slot.y < cards.contentY + cards.height + 240
            function request() {
                if (nearby && group && !group.audio && tvmaze.enabled) tvmaze.request(group.path)
            }
            onNearbyChanged: request()
            onGroupChanged: request()
            Connections {
                target: tvmaze
                function onSettingsChanged() { card.request() }
            }
            Rectangle {
                id: art
                x: card.group.audio ? card.paddingY : 0
                y: (card.summaryHeight - height) / 2
                width: card.group.audio ? Math.min(144, Math.floor(card.width * .25))
                    : home.narrow ? 0 : tvmaze.options.posters ? 144 : Math.min(190, card.width * .28)
                height: card.group.audio ? width : card.summaryHeight
                visible: width > 0
                clip: true; color: ui.background
                Rectangle {
                    visible: !still.visible
                    anchors.fill: parent
                    gradient: Gradient {
                        GradientStop { position: 0; color: home.accent }
                        GradientStop { position: 1; color: ui.background }
                    }
                    opacity: .33
                }
                HistoryGlyph { visible: !card.group.audio; symbol: "film"; width: 48; height: 48; anchors.centerIn: parent }
                Glyph { visible: card.group.audio && !still.visible; symbol: "audio"; ink: ui.muted; width: 44; height: 44; anchors.centerIn: parent }
                Image {
                    id: still
                    objectName: "historyStill"
                    anchors.fill: parent
                    fillMode: card.group.audio ? Image.PreserveAspectFit : Image.PreserveAspectCrop
                    asynchronous: true; cache: false
                    source: card.nearby && art.visible && !remote.shown ? card.group.still : ""
                    visible: status === Image.Ready && sourceSize.width > 1
                }
                Rectangle { anchors.fill: parent; color: ui.background; visible: remote.shown }
                Image {
                    id: remote
                    anchors.fill: parent; objectName: "historyArtwork"
                    asynchronous: true
                    fillMode: Image.PreserveAspectCrop
                    source: card.nearby && !home.narrow ? card.tv.poster || card.tv.still || "" : ""
                    // The widest the picture gets, and height in steps, so resizing the window rarely decodes it again.
                    sourceSize: Qt.size(tvmaze.options.posters ? 144 : 190, 64 * Math.ceil(height / 64))
                    // Stays true while the same picture is decoded again for a new height or display.
                    property bool shown: false
                    onSourceChanged: keep(false)
                    onStatusChanged: if (status === Image.Ready || status === Image.Error) keep(status === Image.Ready)
                    function keep(on) {
                        shown = on
                        // Qt 6.8 and later can leave the old picture up until then.
                        if (remote.retainWhileLoading !== undefined) remote.retainWhileLoading = on
                    }
                }
                // Round just the two outside corners without clipping the poster's right edge.
                Repeater {
                    model: card.group.audio ? 0 : fileList.visible || lineList.visible ? 1 : 2
                    Canvas {
                        required property int index
                        property color canvasColor: ui.background
                        onCanvasColorChanged: requestPaint()
                        width: 16; height: 16
                        y: index ? art.height - height : 0; transformOrigin: Item.Center
                        transform: Scale { origin.y: 8; yScale: index ? -1 : 1 }
                        onPaint: {
                            const c = getContext("2d")
                            c.reset(); c.fillStyle = canvasColor
                            c.beginPath(); c.moveTo(0,0); c.lineTo(0,16)
                            c.arc(16,16,16,Math.PI,1.5*Math.PI)
                            c.closePath(); c.fill()
                        }
                    }
                }
            }
            ColumnLayout {
                id: body
                x: art.x + art.width + card.paddingX; y: Math.round((card.summaryHeight - implicitHeight) / 2)
                width: card.width - x - card.paddingX
                spacing: 4
                RowLayout {
                    Layout.fillWidth: true; Layout.minimumWidth: 0; spacing: 8
                    Text {
                        objectName: "historyTitle"
                        Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.maximumWidth: Math.ceil(implicitWidth)
                        text: card.group.audio && !card.multipleTracks ? card.group.title
                            : card.tv.name || card.group.show || card.group.title
                        textFormat: Text.PlainText
                        font.pixelSize: home.narrow ? 19 : 24; font.weight: Font.DemiBold
                        color: ui.text; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                    }
                    Text {
                        visible: !!text && !home.narrow && body.width > 500
                        text: card.multipleTracks ? qsTr("%1 tracks").arg(card.group.history.length) : card.tv.progress || ""
                        color: ui.muted; font.pixelSize: 11; padding: 4
                        Rectangle { anchors.fill: parent; radius: 10; color: ui.field; z: -1 }
                    }
                    Action {
                        visible: !card.group.audio && tvmaze.enabled
                        glyph: "info"; plain: true; hint: qsTr("Series details and TVmaze match")
                        onClicked: home.showDetails(card.group.path)
                    }
                    Item { Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.preferredWidth: 0 }
                    Text {
                        text: card.group.when; color: ui.muted; font.pixelSize: 11
                        visible: !home.narrow || body.width > 330
                    }
                    Action {
                        objectName: "historyRemoveCard"
                        glyph: "trash"; hint: card.group.audio ? qsTr("Remove this folder’s audio from history")
                            : qsTr("Remove this folder’s videos from history")
                        onClicked: historyModel.removeFolder(card.group.folder, card.group.audio)
                    }
                }
                Text {
                    Layout.fillWidth: true; Layout.minimumWidth: 0
                    text: card.group.audio ? [card.multipleTracks ? card.group.title : "", card.group.artist,
                                              card.group.format].filter(Boolean).join("  ·  ")
                        : [card.tv.episodeLabel || card.group.episodeLabel, card.tv.episodeTitle,
                           /^episode$/i.test(card.group.chapter) ? "" : card.group.chapter].filter(Boolean).join("  ·  ")
                    color: ui.muted; textFormat: Text.PlainText; font.pixelSize: 13; font.weight: Font.DemiBold
                    wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                }
                Text {
                    Layout.fillWidth: true; Layout.minimumWidth: 0
                    visible: !!text && (home.narrow || body.width <= 500)
                    text: card.tv.progress || ""; color: ui.muted; font.pixelSize: 11
                }
                Text {
                    Layout.fillWidth: true; Layout.minimumWidth: 0
                    visible: !!text; text: card.tv.episodeSummary || ""
                    color: ui.muted; textFormat: Text.PlainText; font.pixelSize: 11
                    wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                    HoverHandler { id: summaryHover }
                    ToolTip.text: text; ToolTip.visible: truncated && summaryHover.hovered
                }
                RowLayout {
                    Layout.fillWidth: true; visible: !!card.tv.missing
                    HistoryGlyph { ink: ui.dark ? "#ff9800" : "#9c4600"; symbol: "warning"; implicitWidth: 13; implicitHeight: 13 }
                    Text {
                        Layout.fillWidth: true; Layout.minimumWidth: 0
                        text: card.tv.missing || ""; color: ui.dark ? "#ff9800" : "#9c4600"
                        font.pixelSize: 11; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                    }
                }
                RowLayout {
                    Layout.fillWidth: true; Layout.minimumWidth: 0; spacing: 4
                    readonly property bool away: !!card.group.place
                    Glyph { implicitWidth: 13; implicitHeight: 13; symbol: "folder"; ink: ui.muted }
                    Text {
                        Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.maximumWidth: Math.ceil(implicitWidth)
                        text: card.group.displayFolder; textFormat: Text.PlainText
                        font.pixelSize: 11; font.underline: !parent.away; color: ui.muted; elide: Text.ElideMiddle
                        Accessible.role: parent.away ? Accessible.StaticText : Accessible.Link
                        Accessible.onPressAction: if (!parent.away) historyModel.reveal(card.group.folder)
                    }
                    HistoryGlyph { visible: !parent.away; implicitWidth: 12; implicitHeight: 12; symbol: "external" }
                    Item { Layout.fillWidth: true; Layout.preferredWidth: 0 }
                    HoverHandler { enabled: !parent.away; cursorShape: Qt.PointingHandCursor }
                    TapHandler { enabled: !parent.away; onTapped: historyModel.reveal(card.group.folder) }
                }
                Rectangle {
                    visible: card.group.duration > 0
                    Layout.fillWidth: true; Layout.topMargin: 9; Layout.preferredHeight: 4; radius: 2; color: ui.border
                    Rectangle {
                        width: parent.width * (card.group.watched ? 1 : Math.min(1, card.group.position / Math.max(1, card.group.duration)))
                        height: parent.height; radius: 2; color: card.group.watched ? ui.surface(.33) : home.accent
                    }
                }
                RowLayout {
                    Layout.fillWidth: true; Layout.bottomMargin: 9
                    Text { text: card.group.clock; color: ui.muted; font.pixelSize: 11 }
                    Row {
                        visible: !!card.group.bookmarks; spacing: 3
                        Glyph { width: 12; height: 12; symbol: "bookmark"; ink: ui.muted }
                        Text { text: card.group.bookmarks; color: ui.muted; font.pixelSize: 11 }
                    }
                    Item { Layout.fillWidth: true }
                    HistoryGlyph { visible: card.group.watched; symbol: "finished"; implicitWidth: 12; implicitHeight: 12 }
                    Text {
                        text: card.group.watched ? qsTr("Finished") : card.group.audio
                            ? qsTr("%1% played").arg(card.group.percent) : qsTr("%1% watched").arg(card.group.percent)
                        color: ui.muted; font.pixelSize: 11
                    }
                }
                RowLayout {
                    objectName: "historyPlace"
                    visible: !!card.group.place
                    Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.bottomMargin: 6; spacing: 6
                    HistoryGlyph {
                        Layout.alignment: Qt.AlignTop; Layout.topMargin: 1
                        implicitWidth: 14; implicitHeight: 14
                        symbol: card.group.place === "disconnected" ? "drive" : "warning"; ink: ui.text
                    }
                    Text {
                        objectName: "historyPlaceText"
                        Layout.fillWidth: true; Layout.minimumWidth: 0
                        text: card.group.placeText || ""; textFormat: Text.PlainText
                        color: ui.text; font.pixelSize: 13; font.weight: Font.Medium
                        wrapMode: Text.Wrap; maximumLineCount: 3; elide: Text.ElideRight
                        Accessible.role: Accessible.StaticText; Accessible.name: text
                    }
                }
                Row {
                    spacing: body.width < 320 ? 6 : 12
                    Action {
                        objectName: "locateFolder"
                        visible: !!card.group.place
                        // Outlined on every card, also where it's the only way back. The filled button is the one that plays.
                        glyph: "folder"
                        width: Math.min(implicitWidth, body.width - seeFiles.width - parent.spacing)
                        text: qsTr("Locate Folder…")
                        hint: qsTr("Choose where this folder is now")
                        onClicked: historyModel.locate(card.group.folder)
                    }
                    Action {
                        id: resume
                        objectName: "continueWatching"
                        visible: !card.group.place
                        primary: true; glyph: card.hasNext ? "next" : "play"
                        width: Math.min(implicitWidth, body.width - seeFiles.width - parent.spacing)
                        text: card.group.loading ? qsTr("Loading…") : !card.group.available ? qsTr("Unavailable")
                            : card.group.audio && !card.group.watched ? (card.group.position > 0 ? qsTr("Resume") : qsTr("Play"))
                            : !card.group.watched ? (body.width < 290 ? qsTr("Continue") : qsTr("Continue Watching"))
                            : !card.hasNext ? qsTr("Play Again") : card.group.audio ? qsTr("Play Next Track") : qsTr("Play Next File")
                        enabled: !card.group.loading && card.group.available
                        onClicked: home.playFile(home.continuation(card.group))
                    }
                    Action {
                        id: seeFiles
                        objectName: "seeFiles"
                        readonly property string label: card.group.expanded ? qsTr("Hide Files") : qsTr("See Files")
                        readonly property string arrow: card.group.expanded ? "up" : "down"
                        text: body.width < 246 ? "" : label
                        glyph: iconOnly ? arrow : ""
                        hint: iconOnly ? label : ""
                        trailing: iconOnly ? "" : arrow
                        anchors.verticalCenter: resume.verticalCenter
                        onClicked: historyModel.expand(card.group.folder, card.group.audio, !card.group.expanded)
                    }
                }
            }
            HistoryFiles {
                id: fileList
                y: card.summaryHeight; width: parent.width
                group: card.group
                rows: group.expanded ? group.files
                    : home.filtering && (!group.audio || card.multipleTracks) ? card.modelData.rows : []
                viewport: cards; cardY: card.slot.y + card.y
                onOptions: entry => home.showOptions(entry)
            }
            HistoryLines {
                id: lineList
                y: card.summaryHeight + (fileList.visible ? fileList.height : 0); width: parent.width
                lines: card.modelData.lines ?? null
                onChosen: (path, time) => home.lookUp(path, time)
                onMoreRequested: historyLines.showMore(card.group.folder)
                onCreateRequested: files => home.createRequested(files)
            }
            Rectangle { anchors.fill: parent; radius: parent.radius; color: "transparent"; border.color: ui.surface(.13) }
        }
    }
    Rectangle {
        id: opening
        objectName: "historyOpening"
        // Over the start screen too.
        z: 101
        visible: home.opening.length > 0
        anchors { horizontalCenter: parent.horizontalCenter; bottom: removal.visible ? removal.top : parent.bottom }
        anchors.bottomMargin: removal.visible ? 8 : removal.anchors.bottomMargin
        width: Math.min(home.width - 24, openingText.implicitWidth + 32)
        height: removal.height
        radius: 12; color: ui.panel; border.color: ui.track
        Text {
            id: openingText
            anchors { left: parent.left; right: parent.right; margins: 16; verticalCenter: parent.verticalCenter }
            text: home.opening; textFormat: Text.PlainText; elide: Text.ElideMiddle
            color: ui.text; font.pixelSize: 13
        }
    }
    Rectangle {
        id: removal
        visible: historyModel.removedName.length > 0
        anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: home.compact ? 8 : 20 }
        width: Math.min(home.width - 24, message.implicitWidth + undo.width + 36)
        height: undo.height + 16
        radius: 12; color: ui.panel; border.color: ui.track
        MouseArea { anchors.fill: parent }
        Text {
            id: message
            anchors { left: parent.left; leftMargin: 16; right: undo.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
            text: qsTr("Removed %1").arg(historyModel.removedName)
            textFormat: Text.PlainText; elide: Text.ElideMiddle
            color: ui.text; font.pixelSize: 13
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
        Action {
            id: undo
            objectName: "historyUndo"
            anchors { right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter }
            primary: true; text: qsTr("Undo")
            onClicked: historyModel.undoRemoval()
        }
    }
    OnDemand { id: details; HistoryDetails {} }
    PanelPopup {
        id: options
        objectName: "historyOptions"
        property var entry: ({})
        anchors.centerIn: parent; modal: true; focus: true
        width: Math.min(Math.max(440, actions.naturalWidth + 32), home.width - 24)
        height: Math.min(home.height - 16, 2 * padding + title.implicitHeight + actions.implicitHeight + 16
                         + (bookmarks.count > 0 ? bookmarkTitle.implicitHeight + 24 + bookmarks.count * 32 : 0))
        padding: 16
        background: Rectangle { color: ui.panel; radius: 12; border.color: ui.track }
        contentItem: ColumnLayout {
            spacing: 12
            Text {
                id: title
                text: options.entry.name || ""; textFormat: Text.PlainText; color: ui.text; font.pixelSize: 15; font.bold: true
                Layout.fillWidth: true; Layout.minimumWidth: 0; elide: Text.ElideMiddle
            }
            Text { id: bookmarkTitle; visible: bookmarks.count > 0; text: qsTr("Open at Bookmark"); font.pixelSize: 12; color: ui.muted }
            ListView {
                id: bookmarks
                objectName: "historyMarks"
                visible: count > 0
                Layout.fillHeight: true; Layout.fillWidth: true; Layout.minimumHeight: 0
                clip: true; model: options.entry.marks || []
                ScrollBar.vertical: ScrollBar {}
                delegate: ItemDelegate {
                    id: mark
                    required property var modelData
                    width: bookmarks.width; height: 32; horizontalPadding: 6; verticalPadding: 0
                    text: nav.timestamp(modelData.time, true) + "    " + (modelData.label || "")
                    enabled: !!options.entry.available
                    background: Rectangle { radius: 6; color: mark.hovered || mark.visualFocus ? ui.track : ui.field }
                    contentItem: Text { text: mark.text; textFormat: Text.PlainText; color: ui.text; font.pixelSize: 13; elide: Text.ElideRight; verticalAlignment: Text.AlignVCenter }
                    onClicked: {
                        const path = options.entry.path
                        const time = modelData.time
                        options.close()
                        playback.openAt(path, time)
                    }
                }
            }
            GridLayout {
                id: actions
                readonly property real naturalWidth: reveal.implicitWidth + cancel.implicitWidth + 8
                    + (options.entry.recent ? remove.implicitWidth + 24 : 0)
                readonly property bool stacked: options.availableWidth < naturalWidth
                Layout.fillWidth: true; columnSpacing: 8; rowSpacing: 8
                columns: stacked ? 1 : 4
                Action {
                    id: remove
                    objectName: "historyRemoveFile"
                    glyph: "trash"; destructive: true
                    Layout.fillWidth: actions.stacked
                    text: qsTr("Remove from History"); visible: !!options.entry.recent
                    onClicked: { options.close(); historyModel.removeFile(options.entry.path) }
                }
                Item { visible: !actions.stacked; Layout.fillWidth: true }
                Action {
                    id: cancel
                    objectName: "historyCancel"
                    Layout.fillWidth: actions.stacked
                    text: qsTr("Cancel"); onClicked: options.close()
                }
                Action {
                    id: reveal
                    objectName: "historyReveal"
                    glyph: "external"; Layout.fillWidth: actions.stacked
                    text: Qt.platform.os === "osx" ? qsTr("Show in Finder") : qsTr("Show in folder")
                    enabled: !!options.entry.available
                    onClicked: { options.close(); historyModel.revealFile(options.entry.path) }
                }
            }
        }
    }
    component HistoryDialog: Dialog {
        id: dialog
        required property string message
        property string destructiveAction: ""
        anchors.centerIn: parent
        width: Math.min(360, home.width - 24)
        modal: true; focus: true
        padding: 18
        header: null
        footer: null
        background: Rectangle { color: ui.panel; radius: 12; border.color: ui.track }
        Overlay.modal: Rectangle { color: "#66000000" }
        onOpened: (cancelButton.visible ? cancelButton : acceptButton).forceActiveFocus()
        contentItem: ColumnLayout {
            spacing: 8
            Text {
                Layout.fillWidth: true; Layout.minimumWidth: 0
                text: dialog.title; textFormat: Text.PlainText; wrapMode: Text.Wrap
                font.pixelSize: 16; font.weight: Font.DemiBold; color: ui.text
            }
            Text {
                Layout.fillWidth: true; Layout.minimumWidth: 0
                text: dialog.message; textFormat: Text.PlainText; wrapMode: Text.Wrap
                font.pixelSize: 13; color: ui.muted
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight; Layout.topMargin: 10
                spacing: 8
                Action {
                    id: cancelButton
                    objectName: dialog.objectName + "Cancel"
                    visible: !!dialog.destructiveAction
                    text: qsTr("Cancel")
                    onClicked: dialog.reject()
                    Keys.onReturnPressed: dialog.reject()
                    Keys.onEnterPressed: dialog.reject()
                }
                Action {
                    id: acceptButton
                    objectName: dialog.objectName + "Accept"
                    text: dialog.destructiveAction || qsTr("OK")
                    destructive: !!dialog.destructiveAction
                    primary: !destructive
                    horizontalPadding: destructive ? 12 : 24
                    onClicked: dialog.accept()
                    Keys.onReturnPressed: dialog.accept()
                    Keys.onEnterPressed: dialog.accept()
                }
            }
        }
    }
    OnDemand {
        id: unavailable
        HistoryDialog {
            objectName: "folderUnavailable"
            title: qsTr("Cannot open this folder")
            message: qsTr("Check that the folder still exists and you have permission to open it.")
        }
    }
    OnDemand {
        id: mismatch
        HistoryDialog {
            objectName: "locateMismatch"
            property string folder: ""
            property string file: ""
            title: qsTr("“%1” doesn’t have this folder’s files").arg(folder)
            message: qsTr("Choose the folder that now holds “%1”.").arg(file)
        }
    }
    OnDemand {
        id: confirm
        HistoryDialog {
            objectName: "clearHistoryDialog"
            title: home.mediaFilter === 2 ? qsTr("Clear audio history?")
                : home.mediaFilter === 1 ? qsTr("Clear video history?") : qsTr("Clear history?")
            message: qsTr("Your files, bookmarks and playback positions will be kept.")
            destructiveAction: qsTr("Clear history")
            onAccepted: {
                if (home.mediaFilter) historyModel.clearType(home.mediaFilter === 2)
                else historyModel.clear()
            }
        }
    }
}
