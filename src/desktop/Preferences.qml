import QtQuick
import QtQuick.Window
import QtQuick.Controls.Basic

Item {
    id: settings
    objectName: "settingsWindow"
    anchors.fill: parent
    visible: windowed ? floatingOpen : dialog.visible
    property int page: 0
    // Picture in picture and the mini player are too small to hold Settings, and
    // opening it shouldn't end them. There it gets a window of its own.
    property bool windowed: false
    property bool floatingOpen: false
    readonly property bool embedded: !windowed && dialog.visible
    // Both windows count as active while either has focus, so shortcuts go by where the keys land.
    readonly property bool focused: floatingOpen && floating.activeFocusItem !== null

    function open() { present(shell.compact) }
    function openModels() {
        page = 3
        open()
        Qt.callLater(() => { if (page === 3 && pageLoader.item) pageLoader.item.showModels() })
    }
    function present(separate) {
        // Show the new place before leaving the old one, so the open page keeps its unsaved changes.
        if (separate) {
            floatingOpen = true
            windowed = true
            dialog.close()
            // The smoke renderer never maps a second window.
            if (!headless) {
                // Centering on the small player in a screen corner would put Settings partly off screen.
                if (!floating.visible && floating.visibility !== Window.Minimized) {
                    floating.x = settings.Screen.virtualX + Math.max(0, (settings.Screen.width - floating.width) / 2)
                    floating.y = settings.Screen.virtualY + Math.max(0, (settings.Screen.height - floating.height) / 2)
                }
                if (floating.visibility === Window.Minimized) floating.showNormal()
                else floating.show()
                floating.raise()
                floating.requestActivate()
            }
        } else {
            dialog.open()
            windowed = false
            floatingOpen = false
            floating.hide()
        }
        // Keys must reach Settings even when no page takes the focus.
        view.forceActiveFocus()
        sidebar.select(page)
    }
    function close() {
        floatingOpen = false
        floating.hide()
        dialog.close()
    }
    Connections {
        target: shell
        // A separate window would be left behind in another space on macOS.
        function onFullscreenChanged() { if (shell.fullscreen && settings.floatingOpen) settings.present(false) }
    }

    Window {
        id: floating
        title: qsTr("Settings")
        width: Math.min(880, Screen.desktopAvailableWidth - 24)
        height: Math.min(780, Screen.desktopAvailableHeight - 64)
        minimumWidth: 660; minimumHeight: 360
        color: ui.background
        transientParent: settings.Window.window
        onClosing: settings.floatingOpen = false
    }
    PanelPopup {
        id: dialog
        objectName: "settingsDialog"
        // Small windows give all their space to Settings. Larger ones keep the player in view.
        readonly property bool filled: parent.width < 700 || parent.height < 420
        readonly property int margin: filled ? 0 : 24
        parent: settings.parent
        anchors.centerIn: parent
        width: Math.min(parent.width - 2 * margin, 880)
        height: Math.min(parent.height - 2 * margin, 780)
        padding: 0
        modal: true
        focus: true
        // A click outside closes Settings, unless it would discard what the open page holds unsaved,
        // such as a theme being edited or a sign-in being typed.
        closePolicy: pageLoader.item && pageLoader.item.unsaved ? Popup.CloseOnEscape
                                                                 : Popup.CloseOnEscape | Popup.CloseOnPressOutside
        background: Rectangle { radius: dialog.filled ? 0 : 15; color: ui.background }
        contentItem: Item {}
        FocusScope {
            id: view
            readonly property bool narrow: width < 620
            readonly property bool framed: !settings.windowed && !dialog.filled
            parent: settings.windowed ? floating.contentItem : dialog.contentItem
            anchors.fill: parent
            focus: true
            Shortcut { sequence: "Escape"; enabled: settings.focused; onActivated: settings.close() }
            Accessible.role: Accessible.Dialog
            Accessible.name: qsTr("Settings")
            // Also handle Close when the focused control receives the key directly.
            Keys.onPressed: event => {
                if (!event.matches(StandardKey.Close)) return
                event.accepted = true
                if (!event.isAutoRepeat) settings.close()
            }
            Rectangle {
                id: side
                width: view.narrow ? 53 : 169; height: parent.height
                radius: view.framed ? dialog.background.radius : 0; color: ui.panel
                // Round only the dialog's own corners.
                Rectangle { anchors.right: parent.right; width: parent.radius; height: parent.height; color: parent.color }
                Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: ui.border }
                Flickable {
                    id: destinations
                    anchors { fill: parent; rightMargin: 1 }
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    contentHeight: sidebar.height + 2 * sidebar.y
                    function reveal(item) {
                        contentY = Math.max(0, Math.min(item.y, Math.max(contentY, item.y + item.height + 2 * sidebar.y - height)))
                    }
                    Column {
                        id: sidebar
                        readonly property bool compact: side.height < 440
                        x: 10; y: compact ? 8 : 14; width: side.width - 21; spacing: 2
                        // Keep page numbers stable for links into Settings.
                        readonly property var pages: [appearance, controller, video, subtitles, finder, online, tvmazeTab, updatesTab, audio, general]
                        function select(index) {
                            if (!pages[index] || !pages[index].visible) return
                            settings.page = index
                            pages[index].forceActiveFocus()
                            destinations.reveal(pages[index])
                        }
                        function move(index, step) {
                            const order = [0, 1, 7, 9, 2, 8, 3, 4, 5, 6]
                            let position = order.indexOf(index)
                            do { index = order[position += step] } while (pages[index] && !pages[index].visible)
                            select(index)
                        }
                        component Destination: Button {
                            id: dest
                            required property int number
                            required property string symbol
                            readonly property bool chosen: settings.page === number
                            width: sidebar.width; height: sidebar.compact ? 26 : 32; padding: 8
                            Accessible.name: text
                            Accessible.checked: chosen
                            ToolTip.visible: view.narrow && hovered
                            ToolTip.text: text
                            ToolTip.delay: 500
                            onClicked: sidebar.select(number)
                            Keys.onUpPressed: sidebar.move(number, -1)
                            Keys.onDownPressed: sidebar.move(number, 1)
                            background: Rectangle {
                                radius: 6
                                color: dest.chosen ? ui.accent : dest.hovered ? ui.field : "transparent"
                                border.color: dest.visualFocus ? ui.ink : "transparent"
                            }
                            contentItem: Row {
                                spacing: 8
                                Glyph { width: 16; height: 16; symbol: dest.symbol; ink: dest.chosen ? ui.accentInk : ui.muted }
                                Text {
                                    visible: !view.narrow
                                    text: dest.text; font.pixelSize: 13
                                    font.weight: dest.chosen ? Font.Bold : Font.Medium
                                    color: dest.chosen ? ui.accentInk : ui.text
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                            }
                        }
                        component GroupHeading: Text {
                            visible: !view.narrow
                            topPadding: sidebar.compact ? 9 : 16; bottomPadding: 4; leftPadding: 8
                            font.pixelSize: 11; font.bold: true; color: ui.muted
                        }
                        Destination { id: appearance; objectName: "appearanceSettings"; number: 0; text: qsTr("Appearance"); symbol: "palette" }
                        Destination { id: controller; objectName: "controllerSettings"; number: 1; text: qsTr("Controller"); symbol: "sliders" }
                        Destination { id: updatesTab; objectName: "updatesSettings"; number: 7; text: qsTr("Updates"); symbol: "refresh" }
                        GroupHeading { text: qsTr("Playback") }
                        Destination { id: general; objectName: "generalSettings"; number: 9; text: qsTr("General"); symbol: "playCircle" }
                        Destination { id: video; objectName: "videoSettings"; number: 2; text: qsTr("Video"); symbol: "video" }
                        Destination { id: audio; objectName: "audioSettings"; number: 8; text: qsTr("Audio"); symbol: "audio" }
                        Destination { id: subtitles; objectName: "subtitleSettings"; number: 3; text: qsTr("Subtitles"); symbol: "cc" }
                        GroupHeading { text: qsTr("Integrations") }
                        Destination {
                            id: finder; objectName: "finderSettings"; number: 4
                            visible: finderTracking.offered
                            text: Qt.platform.os === "osx" ? qsTr("Finder") : qsTr("File manager"); symbol: "folder"
                        }
                        Destination { id: online; objectName: "onlineSettings"; number: 5; text: qsTr("OpenSubtitles"); symbol: "cc" }
                        Destination { id: tvmazeTab; objectName: "tvmazeSettings"; number: 6; text: qsTr("TVmaze"); symbol: "tv" }
                    }
                }
            }
            IconButton {
                id: closeButton
                objectName: "closeSettings"
                anchors { top: parent.top; right: parent.right; topMargin: sidebar.compact ? 2 : 8; rightMargin: sidebar.compact ? 2 : 8 }
                width: sidebar.compact ? 24 : 28; height: width
                symbol: "close"; label: qsTr("Close")
                visible: !settings.windowed
                onClicked: settings.close()
            }
            ScrollView {
                id: scroll
                objectName: "settingsScroll"
                x: side.width; y: settings.windowed ? 0 : closeButton.y + closeButton.height
                width: parent.width - x; height: parent.height - y
                clip: true
                contentWidth: width
                contentHeight: pageLoader.y + pageLoader.height + (settings.page === 1 ? 0 : 20)
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                // Keep a control reached with the keyboard in view.
                readonly property Item focused: Window.activeFocusItem
                onFocusedChanged: Qt.callLater(revealFocus)
                function revealFocus() {
                    if (!focused || !focused.visualFocus) return
                    let parent = focused
                    while (parent && parent !== pageLoader) parent = parent.parent
                    if (!parent) return
                    reveal(focused)
                }
                function reveal(item) {
                    const view = scroll.contentItem
                    const top = item.mapToItem(view.contentItem, 0, 0).y - 12, bottom = top + item.height + 24
                    // Something taller than the view shows its top.
                    if (top < view.contentY || bottom - top > view.height) view.contentY = Math.max(0, top)
                    else if (bottom > view.contentY + view.height)
                        view.contentY = Math.min(bottom, view.contentHeight) - view.height
                }
                Loader {
                    id: pageLoader
                    x: 20; y: settings.windowed ? 20 : sidebar.compact ? 0 : 4; width: scroll.width - 40
                    active: settings.visible
                    height: settings.page === 1 ? scroll.height - y : implicitHeight
                    sourceComponent: [gallery, layoutPage, videoPage, subtitlePage, finderPage, onlinePage, seriesPage, updatePage, audioPage, generalPage][settings.page]
                    onLoaded: scroll.contentItem.contentY = 0
                    Connections {
                        target: settings
                        function onPageChanged() { scroll.contentItem.contentY = 0 }
                    }
                }
            }
            // Drawn last so the edge shows over the sidebar, including against a black video.
            Rectangle {
                anchors.fill: parent
                visible: view.framed
                radius: dialog.background.radius; color: "transparent"; border.color: ui.border
            }
            Component { id: gallery; AppearancePage {} }
            Component { id: layoutPage; ControllerPage {} }
            Component { id: generalPage; PlaybackPage { onSubtitles: sidebar.select(3) } }
            Component { id: videoPage; VideoPage {} }
            Component { id: audioPage; AudioPage { onReveal: item => scroll.reveal(item) } }
            Component {
                id: subtitlePage
                SubtitlesPage {
                    onDownloads: sidebar.select(5)
                    onReveal: item => scroll.reveal(item)
                }
            }
            Component { id: finderPage; FinderPage {} }
            Component { id: onlinePage; OpenSubtitlesPage { onStyling: sidebar.select(3) } }
            Component { id: seriesPage; TVmazePage {} }
            Component { id: updatePage; UpdatesPage {} }
        }
    }
}
