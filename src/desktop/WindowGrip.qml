import QtQuick

MouseArea {
    id: grip
    property int edges: 0
    property bool manual: false
    // Leave the keys with a modal prompt that this grip sits above.
    property bool takesFocus: true
    // Presses over these items pass through to them instead of starting a drag.
    property list<Item> exclude
    preventStealing: true
    cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
    containmentMask: exclude.length ? outsideExclude : null
    QtObject {
        id: outsideExclude
        function contains(point: point): bool {
            if (point.x < 0 || point.y < 0 || point.x >= grip.width || point.y >= grip.height) return false
            for (const item of grip.exclude)
                if (item.visible && item.contains(item.mapFromItem(grip, point.x, point.y))) return false
            return true
        }
    }
    onPressed: mouse => {
        // In picture in picture and the mini player this area covers the picture.
        if (takesFocus) forceActiveFocus()
        manual = !shell.startDrag(edges, mapToGlobal(mouse.x, mouse.y))
    }
    onPositionChanged: mouse => {
        if (pressed && manual) shell.dragTo(mapToGlobal(mouse.x, mouse.y))
    }
    onDoubleClicked: if (!edges) shell.restore()
}
