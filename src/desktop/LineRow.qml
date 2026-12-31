import QtQuick
import QtQuick.Controls.Basic

// A line that was found, with its time and the words that were searched for in bold.
ItemDelegate {
    id: row
    // As HTML, with the words in <b>, and as it's read out.
    required property string line
    required property string spoken
    required property string timestamp
    // Its episode, such as "S01E03".
    required property string place
    required property bool current
    height: words.height + 18
    padding: 0
    Accessible.name: [place, timestamp, spoken].join(", ")
    background: Rectangle {
        radius: 8
        color: row.current ? Qt.rgba(ui.accent.r, ui.accent.g, ui.accent.b, .14) : row.hovered ? ui.field : ui.surface(.025)
        border.color: row.visualFocus ? ui.surface(.6) : "transparent"
    }
    contentItem: Item {
        SettingsText {
            id: time
            x: 10; y: 10; width: implicitWidth; lineHeight: 18
            text: row.timestamp; secondary: !row.current; font.pixelSize: 11
            font.family: Qt.platform.os === "osx" ? "Menlo" : Qt.platform.os === "windows" ? "Consolas" : "monospace"
        }
        SettingsText {
            id: words
            x: Math.max(54, time.x + time.width + 8); y: 9; width: parent.width - x - 10; lineHeight: 18
            textFormat: Text.StyledText; color: ui.surface(.68)
            text: row.line.replace(/<b>/g, '<b><font color="' + ui.surface(1) + '">').replace(/<\/b>/g, "</font></b>")
        }
    }
}
