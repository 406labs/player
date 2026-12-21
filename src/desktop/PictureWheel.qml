import QtQuick

// Like Up and Down, the wheel changes volume, or speed with Option/Alt.
// Leaves clicks and drags to the items underneath.
MouseArea {
    id: area
    acceptedButtons: Qt.NoButton
    // One notch of a mouse wheel. Fine wheels and touchpads send parts of one.
    readonly property int notch: 120
    // A pause this long ends a gesture, so what is left of it doesn't add to the next.
    readonly property int gap: 300
    property real remainder: 0
    property int lastModifiers: 0
    property double last: 0

    onWheel: event => {
        const delta = event.angleDelta
        const modifiers = event.modifiers
        const fine = modifiers === (Qt.AltModifier | Qt.ShiftModifier)
        const speed = fine || modifiers === Qt.AltModifier
        if (!speed && (modifiers & Qt.AltModifier)) {
            event.accepted = false
            return
        }
        // Some platforms turn Shift+wheel into horizontal motion.
        const shiftedWheel = fine && delta.y === 0
        const movement = shiftedWheel ? delta.x : delta.y
        // Sideways scrolling and the glide after the fingers lift do nothing. An event
        // with no movement at all, such as the start or end of a gesture, passes on.
        const sideways = !shiftedWheel && delta.x !== 0 && Math.abs(delta.y) <= Math.abs(delta.x)
        const momentum = event.phase === Qt.ScrollMomentum
        const still = delta.x === 0 && delta.y === 0
        if (!sideways) shell.wheelUsedForPlayback()
        if (sideways || momentum || still) {
            event.accepted = !still
            return
        }
        const now = Date.now()
        // A partial volume notch must never contribute to a speed change or vice versa.
        if (modifiers !== lastModifiers || now - last > gap || remainder * movement < 0) remainder = 0
        lastModifiers = modifiers
        last = now
        remainder += movement
        const steps = remainder > 0 ? Math.floor(remainder / notch) : Math.ceil(remainder / notch)
        if (steps !== 0) {
            remainder -= steps * notch
            if (speed) playback.adjustSpeed(steps, fine)
            else playback.volume += 5 * steps
        }
        event.accepted = true
    }
}
