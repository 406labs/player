import QtQuick

// Holds a page that is created the first time it opens, so an idle window doesn't pay for
// pages nobody has opened. It's kept from then on, unless keep is off. The page becomes a child of the
// item this one is in, exactly as if it had been written there.
Item {
    id: slot
    default required property Component content
    property bool keep: true
    property QtObject item: null
    // A popup still counts while it fades out.
    readonly property bool shown: item !== null && item.visible
    visible: false
    onShownChanged: if (!shown && !keep) Qt.callLater(unload)
    function unload() {
        if (shown || !item) return
        item.destroy()
        item = null
    }
    function load() {
        if (!item) item = content.createObject(slot.parent)
        return item
    }
    function open() { load().open() }
    function close() { if (item) item.close() }
}
