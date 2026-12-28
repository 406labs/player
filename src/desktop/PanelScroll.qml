import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Window

// The part of a dialog that scrolls when the window is small. What Tab reaches comes into view.
ScrollView {
    id: scroll
    required property var panel
    clip: true
    contentWidth: width
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
    readonly property Item focused: Window.activeFocusItem
    onFocusedChanged: Qt.callLater(revealFocus)
    function revealFocus() {
        if (!focused || !focused.visualFocus || !panel.opened) return
        const content = contentItem.contentItem
        let current = focused
        while (current && current !== content) current = current.parent
        if (current) reveal(focused)
    }
    function reveal(item) {
        const y = item.mapToItem(contentItem.contentItem, 0, 0).y
        if (y < contentItem.contentY || item.height > height) contentItem.contentY = Math.max(0, y - 4)
        else if (y + item.height > contentItem.contentY + height)
            contentItem.contentY = Math.min(contentHeight - height, y + item.height + 4 - height)
    }
}
