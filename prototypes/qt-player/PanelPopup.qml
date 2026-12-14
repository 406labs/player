import QtQuick
import QtQuick.Controls.Basic

Popup {
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 150; easing.type: Easing.OutCubic }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; to: 0; duration: 120; easing.type: Easing.InCubic }
    }
}
