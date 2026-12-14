import QtQuick

Rectangle {
    id: card
    default property alias contents: body.data
    property alias spacing: body.spacing
    width: parent.width
    implicitHeight: body.implicitHeight + 32
    radius: 12
    color: ui.panel
    border.color: ui.border
    property Item column: Column {
        id: body
        parent: card
        x: 16; y: 16; width: card.width - 32
        spacing: 12
    }
}
