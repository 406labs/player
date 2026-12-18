import QtQuick
import QtQuick.Window
import QtQuick.Controls.Basic

// The Custom bands, opened from the Equalizer submenu. Like Settings, it gets a
// window of its own in picture in picture and the mini player, which are too small.
Item {
    id: equalizer
    objectName: "equalizerWindow"
    anchors.fill: parent
    visible: windowed ? floatingOpen : dialog.visible
    property bool windowed: false
    property bool floatingOpen: false
    readonly property bool embedded: !windowed && dialog.visible
    readonly property bool focused: floatingOpen && floating.activeFocusItem !== null

    function open() {
        if (shell.compact) {
            floatingOpen = true
            windowed = true
            dialog.close()
            // The smoke renderer never maps a second window.
            if (!headless) {
                if (!floating.visible && floating.visibility !== Window.Minimized) {
                    floating.x = equalizer.Screen.virtualX + Math.max(0, (equalizer.Screen.width - floating.width) / 2)
                    floating.y = equalizer.Screen.virtualY + Math.max(0, (equalizer.Screen.height - floating.height) / 2)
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
        view.forceActiveFocus()
    }
    function close() {
        floatingOpen = false
        floating.hide()
        dialog.close()
    }
    Connections {
        target: shell
        // A separate window would be left behind in another space on macOS.
        function onFullscreenChanged() { if (shell.fullscreen && equalizer.floatingOpen) { equalizer.close(); equalizer.open() } }
    }

    Window {
        id: floating
        title: qsTr("Equalizer")
        // The bands keep their height, so the window only grows sideways.
        readonly property real fitted: body.implicitHeight + 40
        width: 560; height: fitted
        minimumWidth: 420; minimumHeight: fitted; maximumHeight: fitted
        color: ui.background
        transientParent: equalizer.Window.window
        onClosing: equalizer.floatingOpen = false
    }
    PanelPopup {
        id: dialog
        objectName: "equalizerDialog"
        parent: equalizer.parent
        anchors.centerIn: parent
        width: Math.min(parent.width - 24, 560)
        height: Math.min(parent.height - 24, body.implicitHeight + 40)
        padding: 0
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        background: Rectangle { radius: 15; color: ui.background; border.color: ui.border }
        contentItem: Item {}
        FocusScope {
            id: view
            parent: equalizer.windowed ? floating.contentItem : dialog.contentItem
            anchors.fill: parent
            focus: true
            Shortcut { sequence: "Escape"; enabled: equalizer.focused; onActivated: equalizer.close() }
            Accessible.role: Accessible.Dialog
            Accessible.name: qsTr("Equalizer")
            Keys.onPressed: event => {
                if (!event.matches(StandardKey.Close)) return
                event.accepted = true
                if (!event.isAutoRepeat) equalizer.close()
            }
            Flickable {
                anchors.fill: parent
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                contentHeight: body.implicitHeight + 40
                Column {
                    id: body
                    x: 20; y: 20; width: parent.width - 40
                    spacing: 12
                    // Leave room for the player around the dialog in short windows.
                    readonly property bool compact: !equalizer.windowed && equalizer.height < 420
                    Item {
                        width: parent.width; height: 28
                        SettingsText {
                            width: parent.width - 36; anchors.verticalCenter: parent.verticalCenter
                            title: true; text: qsTr("Custom equalizer")
                        }
                        IconButton {
                            objectName: "closeEqualizer"
                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                            width: 28; height: 28
                            symbol: "close"; label: qsTr("Close")
                            visible: !equalizer.windowed
                            onClicked: equalizer.close()
                        }
                    }
                    EqualizerBands {
                        objectName: "dialogBands"
                        width: parent.width
                        compact: body.compact
                        levels: prefs.customBands
                        onMoved: (band, gain) => prefs.setCustomBand(band, gain)
                    }
                    SettingsButton {
                        objectName: "dialogResetEqualizer"
                        text: qsTr("Reset bands")
                        onClicked: prefs.resetCustomBands()
                    }
                }
            }
        }
    }
}
