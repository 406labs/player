import QtQuick
import QtQuick.Controls.Basic

// A minute before the sleep timer stops playback: what will happen, one more
// stretch of time or episode, and a way to turn the timer off.
Item {
    id: warning
    // The width it may take. Narrower than all three pills, the label goes on its own row.
    property real availableWidth: 0
    readonly property real spacing: 4
    readonly property bool stacked: label.implicitWidth + spacing + actions.implicitWidth > availableWidth
    // Narrower still, as in the smallest picture in picture, Cancel timer keeps only its icon.
    readonly property bool narrow: (extend.visible ? extend.implicitWidth + spacing : 0) + fullCancel.implicitWidth > availableWidth
    OverlayPill { id: fullCancel; visible: false; symbol: "close"; text: qsTr("Cancel timer") }
    width: stacked ? Math.max(label.implicitWidth, actions.implicitWidth) : label.implicitWidth + spacing + actions.implicitWidth
    height: stacked ? label.height + spacing + actions.height : label.height
    OverlayPill {
        id: label
        objectName: "sleepWarningLabel"
        x: warning.stacked ? warning.width - width : 0
        symbol: "sleep"; text: sleepTimer.warningText
        // It only tells.
        focusPolicy: Qt.NoFocus; hoverEnabled: false; down: false
        Accessible.role: Accessible.StaticText
    }
    Row {
        id: actions
        x: warning.width - width; y: warning.stacked ? label.height + warning.spacing : 0
        spacing: warning.spacing
        OverlayPill {
            id: extend
            objectName: "sleepExtend"
            visible: sleepTimer.canExtend
            symbol: sleepTimer.countsFiles ? "next" : "history"; text: sleepTimer.extendText
            onClicked: sleepTimer.extend()
        }
        OverlayPill {
            objectName: "sleepCancel"
            symbol: "close"; text: warning.narrow ? "" : fullCancel.text
            Accessible.name: fullCancel.text
            ToolTip.visible: warning.narrow && hovered; ToolTip.delay: 500; ToolTip.text: fullCancel.text
            onClicked: sleepTimer.cancel()
        }
    }
}
