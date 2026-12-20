import QtQuick

// Changes the volume with the wheel, in the same 5% steps as the Up and Down keys.
// Leaves clicks and drags to the items underneath.
MouseArea {
    id: area
    acceptedButtons: Qt.NoButton
    // One notch of a mouse wheel. Fine wheels and touchpads send parts of one.
    readonly property int notch: 120
    // A pause this long ends a gesture, so what is left of it doesn't add to the next.
    readonly property int gap: 300
    property real remainder: 0
    property double last: 0

    onWheel: event => {
        const delta = event.angleDelta
        // Sideways scrolling and the glide after the fingers lift do nothing. An event
        // with no movement at all, such as the start or end of a gesture, passes on.
        const sideways = delta.x !== 0 && Math.abs(delta.y) <= Math.abs(delta.x)
        const momentum = event.phase === Qt.ScrollMomentum
        const still = delta.x === 0 && delta.y === 0
        // Every part of a vertical gesture belongs to the volume, so none of it brings back the controls.
        if (!sideways) shell.wheelUsedForVolume()
        if (sideways || momentum || still) {
            event.accepted = !still
            return
        }
        const now = Date.now()
        if (now - last > gap || (remainder !== 0 && (remainder > 0) !== (delta.y > 0))) remainder = 0
        last = now
        remainder += delta.y
        const steps = remainder > 0 ? Math.floor(remainder / notch) : Math.ceil(remainder / notch)
        if (steps !== 0) {
            remainder -= steps * notch
            playback.volume += 5 * steps
        }
        event.accepted = true
    }
}
