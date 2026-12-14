import QtQuick
import QtQuick.Window
import QtQuick.Controls.Basic

Item {
    id: settings
    objectName: "settingsWindow"
    anchors.fill: parent
    visible: false
    z: 100
    property int page: 0

    function open() {
        visible = true
        if (!headless) {
            if (dialog.visibility === Window.Minimized) dialog.showNormal()
            else dialog.show()
            dialog.raise()
            dialog.requestActivate()
        }
        sidebar.select(page)
    }
    function close() {
        visible = false
        dialog.hide()
    }

    Window {
        id: dialog
        title: qsTr("Settings")
        width: Math.min(880, Screen.desktopAvailableWidth - 24)
        height: Math.min(780, Screen.desktopAvailableHeight - 64)
        minimumWidth: 660; minimumHeight: 360
        color: ui.background
        transientParent: settings.Window.window
        onClosing: settings.visible = false
    }

    // The smoke renderer hosts this same view offscreen without mapping a second window.
    Rectangle {
        id: view
        parent: headless ? settings : dialog.contentItem
        anchors.fill: parent
        visible: settings.visible
        color: ui.background
        Shortcut { sequence: "Escape"; enabled: view.visible; onActivated: settings.close() }
        // Also handle Close when the focused control receives the key directly.
        Keys.onPressed: event => {
            if (!event.matches(StandardKey.Close)) return
            event.accepted = true
            if (!event.isAutoRepeat) settings.close()
        }
        Rectangle {
            width: 169; height: parent.height; color: ui.panel
            Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: ui.border }
            Column {
                id: sidebar
                x: 10; y: 14; width: 148; spacing: 2
                // Keep page numbers stable for links into Settings.
                readonly property var pages: [appearance, controller, play, subtitles, finder, online, tvmazeTab, updatesTab]
                function select(index) {
                    if (!pages[index] || !pages[index].visible) return
                    settings.page = index
                    pages[index].forceActiveFocus()
                }
                function move(index, step) {
                    const order = [0, 1, 2, 3, 7, 4, 5, 6]
                    let position = order.indexOf(index)
                    do { index = order[position += step] } while (pages[index] && !pages[index].visible)
                    select(index)
                }
                component Destination: Button {
                    id: dest
                    required property int number
                    required property string symbol
                    readonly property bool chosen: settings.page === number
                    width: 148; height: 32; padding: 8
                    Accessible.checked: chosen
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
                            text: dest.text; font.pixelSize: 13
                            font.weight: dest.chosen ? Font.Bold : Font.Medium
                            color: dest.chosen ? ui.accentInk : ui.text
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }
                }
                Destination { id: appearance; objectName: "appearanceSettings"; number: 0; text: qsTr("Appearance"); symbol: "palette" }
                Destination { id: controller; objectName: "controllerSettings"; number: 1; text: qsTr("Controller"); symbol: "sliders" }
                Destination { id: play; objectName: "playbackSettings"; number: 2; text: qsTr("Playback"); symbol: "playCircle" }
                Destination { id: subtitles; objectName: "subtitleSettings"; number: 3; text: qsTr("Subtitles"); symbol: "cc" }
                Destination { id: updatesTab; objectName: "updatesSettings"; number: 7; text: qsTr("Updates"); symbol: "refresh" }
                Text {
                    topPadding: 16; bottomPadding: 4; leftPadding: 8
                    font.pixelSize: 11; font.bold: true; color: ui.muted; text: qsTr("Integrations")
                }
                Destination {
                    id: finder; objectName: "finderSettings"; number: 4
                    visible: Qt.platform.os === "osx"
                    text: qsTr("Finder"); symbol: "folder"
                }
                Destination { id: online; objectName: "onlineSettings"; number: 5; text: qsTr("OpenSubtitles"); symbol: "cc" }
                Destination { id: tvmazeTab; objectName: "tvmazeSettings"; number: 6; text: qsTr("TVmaze"); symbol: "tv" }
            }
        }
        ScrollView {
            id: scroll
            objectName: "settingsScroll"
            x: 169; width: parent.width - x; height: parent.height
            clip: true
            contentWidth: width
            contentHeight: pageLoader.height + (settings.page === 1 ? 20 : 40)
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            Loader {
                id: pageLoader
                x: 20; y: 20; width: scroll.width - 40
                active: view.visible
                height: settings.page === 1 ? scroll.height - 20 : implicitHeight
                sourceComponent: [gallery, layoutPage, playbackPage, subtitlePage, finderPage, onlinePage, seriesPage, updatePage][settings.page]
                onLoaded: scroll.contentItem.contentY = 0
                Connections {
                    target: settings
                    function onPageChanged() { scroll.contentItem.contentY = 0 }
                }
            }
        }
        Component { id: gallery; AppearancePage {} }
        Component { id: layoutPage; ControllerPage {} }
        Component { id: playbackPage; PlaybackPage {} }
        Component { id: subtitlePage; SubtitlesPage { onDownloads: sidebar.select(5) } }
        Component { id: finderPage; FinderPage {} }
        Component { id: onlinePage; OpenSubtitlesPage { onStyling: sidebar.select(3) } }
        Component { id: seriesPage; TVmazePage {} }
        Component { id: updatePage; UpdatesPage {} }
    }
}
