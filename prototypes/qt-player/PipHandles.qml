import QtQuick

Item {
    id: handles
    required property real videoHeight
    readonly property int edge: 7
    readonly property int corner: 12

    component Grip: MouseArea {
        required property int edges
        property bool manual: false
        preventStealing: true
        onReleased: shell.finishDrag()
        onPressed: mouse => {
            manual = !shell.startDrag(edges, mapToGlobal(mouse.x, mouse.y))
        }
        onPositionChanged: mouse => {
            if (pressed && manual) shell.dragTo(mapToGlobal(mouse.x, mouse.y))
        }
    }
    Grip {
        objectName: "pipMove"
        onDoubleClicked: shell.togglePip()
        edges: 0
        width: parent.width; height: handles.videoHeight
        cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
    }
    Repeater {
        model: [Qt.LeftEdge, Qt.RightEdge, Qt.TopEdge, Qt.BottomEdge,
                Qt.LeftEdge | Qt.TopEdge, Qt.RightEdge | Qt.TopEdge,
                Qt.LeftEdge | Qt.BottomEdge, Qt.RightEdge | Qt.BottomEdge]
        Grip {
            required property int modelData
            edges: modelData
            objectName: "pipEdge" + edges
            readonly property bool side: !!(edges & (Qt.LeftEdge | Qt.RightEdge))
            readonly property bool end: !!(edges & (Qt.TopEdge | Qt.BottomEdge))
            readonly property int thickness: side && end ? handles.corner : handles.edge
            width: side ? thickness : handles.width - 2 * handles.corner
            height: end ? thickness : handles.height - 2 * handles.corner
            x: !side ? handles.corner : (edges & Qt.RightEdge) ? handles.width - width : 0
            y: !end ? handles.corner : (edges & Qt.BottomEdge) ? handles.height - height : 0
            cursorShape: !side ? Qt.SizeVerCursor : !end ? Qt.SizeHorCursor :
                (edges === (Qt.TopEdge | Qt.LeftEdge) || edges === (Qt.BottomEdge | Qt.RightEdge))
                ? Qt.SizeFDiagCursor : Qt.SizeBDiagCursor
        }
    }
}
