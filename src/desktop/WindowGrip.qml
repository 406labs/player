import QtQuick

MouseArea {
    property int edges: 0
    property bool manual: false
    preventStealing: true
    cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
    onPressed: mouse => {
        // In picture in picture and the mini player this area covers the picture.
        // Keys sent to it reach the player through its parents.
        forceActiveFocus()
        manual = !shell.startDrag(edges, mapToGlobal(mouse.x, mouse.y))
    }
    onPositionChanged: mouse => {
        if (pressed && manual) shell.dragTo(mapToGlobal(mouse.x, mouse.y))
    }
    onDoubleClicked: if (!edges) shell.restore()
}
