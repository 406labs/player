import QtQuick
import QtQuick.Controls.Basic

MenuSeparator {
    horizontalPadding: 8; verticalPadding: 4
    contentItem: Rectangle { implicitHeight: 1; color: ui.dark ? ui.track : ui.border }
}
