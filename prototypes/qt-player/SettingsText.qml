import QtQuick

Text {
    property bool heading: false
    property bool secondary: false
    property bool title: false
    width: parent.width
    font.pixelSize: title ? 17 : 13
    font.weight: heading || title ? Font.Bold : Font.Medium
    color: secondary ? ui.muted : ui.text
    textFormat: Text.PlainText
    wrapMode: Text.Wrap
    lineHeightMode: Text.FixedHeight
    lineHeight: title ? 21 : font.pixelSize + 3
}
