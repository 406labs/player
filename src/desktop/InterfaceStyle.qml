import QtQuick

QtObject {
    readonly property SystemPalette systemColors: SystemPalette {}
    readonly property var builtins: [
        { name:"Mono", light:"#ffffff", lightAccent:"#000000", dark:"#000000", darkAccent:"#ffffff" },
        { name:"Mineral", light:"#e9eef0", lightAccent:"#34778c", dark:"#152126", darkAccent:"#a8d4e0" },
        { name:"Graphite", light:"#f0f1f3", lightAccent:"#70549f", dark:"#17191c", darkAccent:"#b9a7e8" },
        { name:"Paper", light:"#eeece7", lightAccent:"#956329", dark:"#25231f", darkAccent:"#dda76b" }
    ]
    // Editable examples from the reference window, isolated from the Swift app.
    readonly property var examples: [
        { name:"Youtube", light:"#f0f1f3", lightAccent:"#e00000", dark:"#0f0f11", darkAccent:"#ff0000" },
        { name:"Stone", light:"#d4d4d6", lightAccent:"#536572", dark:"#19191b", darkAccent:"#5d6d79" }
    ]
    readonly property var themes: builtins.concat(prefs.appearance.custom || examples)
    // Keep saved and imported theme numbers stable. Mono precedes Mineral (0).
    readonly property int selected: Math.max(0, Math.min(themes.length - 1, Number(prefs.appearance.selected ?? -1) + 1))
    readonly property int mode: prefs.appearance.mode ?? 0
    readonly property bool systemDark: (Qt.platform.os === "linux" ? linuxAppearance.dark : null)
                                       ?? (luminance(systemColors.window) < .18)
    readonly property string variant: mode === 2 || (mode === 0 && systemDark) ? "dark" : "light"
    readonly property color background: themes[selected][variant]
    readonly property color accent: themes[selected][variant + "Accent"]
    readonly property bool supportsThemedIcon: Qt.platform.os === "osx"
    readonly property bool themeAppIcon: supportsThemedIcon && (prefs.appearance.themeAppIcon ?? false)
    readonly property color iconBackground: themeAppIcon ? background : builtins[0].dark
    readonly property color iconAccent: themeAppIcon ? accent : builtins[0].darkAccent
    function updateIcon() { shell.themeIcon(iconBackground, iconAccent) }
    Component.onCompleted: updateIcon()
    onIconBackgroundChanged: Qt.callLater(updateIcon)
    onIconAccentChanged: Qt.callLater(updateIcon)
    readonly property bool dark: luminance(background) < .18
    readonly property color ink: dark ? "#ffffff" : "#000000"
    readonly property color accentInk: luminance(themes[selected][variant + "Accent"]) <= .30 ? "white" : "black"
    readonly property color text: surface(.86)
    readonly property color muted: surface(.57)
    readonly property color panel: surface(.024)
    readonly property color field: surface(.072)
    readonly property color border: surface(.105)
    readonly property color track: surface(.19)
    readonly property color button: dark ? surface(.26) : "#ffffff"
    function luminance(c: color): real {
        function linear(x) { return x <= .04045 ? x / 12.92 : Math.pow((x + .055) / 1.055, 2.4) }
        return .2126 * linear(c.r) + .7152 * linear(c.g) + .0722 * linear(c.b)
    }
    function surface(alpha) { return Qt.tint(background, Qt.rgba(ink.r, ink.g, ink.b, alpha)) }
    function appearance(changes) {
        prefs.appearance = Object.assign({}, prefs.appearance, changes, {selected: (changes.selected ?? selected) - 1})
    }
    readonly property var layout: Object.assign({
        arrangement: 0, size: 1, height: 48, gap: 0, thickness: 8, time: 0,
        episodes: true, previous: true, skip: true, volume: true, audio: true, cc: true, pip: true, full: true
    }, prefs.controller)
    function change(key, value) {
        let changed = Object.assign({}, prefs.controller)
        changed[key] = value
        prefs.controller = changed
    }
    readonly property int buttonSize: [28,32,40][layout.size]
    readonly property int minHeight: Math.max(48, buttonSize + (layout.arrangement ? 46 : 16))
}
