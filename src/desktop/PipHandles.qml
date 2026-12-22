import QtQuick

Item {
    id: handles
    required property real videoHeight
    property string name: "pip"
    property bool takesFocus: true
    property list<Item> exclude
    readonly property int edge: 7
    readonly property int corner: 12

    WindowGrip {
        objectName: handles.name + "Move"
        width: parent.width; height: handles.videoHeight
        takesFocus: handles.takesFocus; exclude: handles.exclude
    }
    Repeater {
        model: [Qt.LeftEdge, Qt.RightEdge, Qt.TopEdge, Qt.BottomEdge,
                Qt.LeftEdge | Qt.TopEdge, Qt.RightEdge | Qt.TopEdge,
                Qt.LeftEdge | Qt.BottomEdge, Qt.RightEdge | Qt.BottomEdge]
        WindowGrip {
            required property int modelData
            edges: modelData
            objectName: handles.name + "Edge" + edges
            takesFocus: handles.takesFocus; exclude: handles.exclude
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
