import QtQuick
import QtQuick.Controls.Basic

Column {
    id: page
    spacing: 16
    readonly property bool builtin: ui.selected < ui.builtins.length
    property int editing: -1
    property var draft: null
    property bool removing: false
    function edit(copy) {
        editing = copy || builtin ? ui.themes.length : ui.selected
        let next = Object.assign({}, ui.themes[ui.selected])
        if (editing === ui.themes.length) next.name += qsTr(" copy")
        draft = next
    }
    function save() {
        const custom = ui.themes.slice(ui.builtins.length)
        custom[editing - ui.builtins.length] = Object.assign({}, draft, { name: draft.name.trim() })
        ui.appearance({selected: editing, custom: custom})
        draft = null
    }
    Item {
        width: parent.width; height: 41
        SettingsText { title: true; text: qsTr("Appearance") }
        SettingsText { y: 25; secondary: true; text: qsTr("One theme, two palettes.") }
        SettingsSegments {
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            label: qsTr("Appearance"); options: [qsTr("System"),qsTr("Light"),qsTr("Dark")]
            current: ui.mode; onChosen: index => ui.appearance({mode:index})
        }
    }
    SettingsCard {
        visible: !page.draft
        SettingsText { heading: true; text: qsTr("Theme") }
        Grid {
            id: grid
            width: parent.width; columns: width >= 510 ? 3 : 2; spacing: 10
            Repeater {
                model: ui.themes
                Button {
                    id: tile
                    required property int index
                    required property var modelData
                    readonly property bool chosen: ui.selected === index
                    readonly property color base: modelData[ui.variant]
                    readonly property color tint: modelData[ui.variant + "Accent"]
                    readonly property color foreground: ui.luminance(base) < .18 ? "white" : "black"
                    width: (grid.width - (grid.columns - 1) * 10) / grid.columns
                    height: 78; padding: 10
                    Accessible.name: modelData.name; Accessible.checked: chosen
                    onClicked: { page.removing = false; ui.appearance({selected:index}) }
                    background: Rectangle {
                        radius: 8; color: tile.base
                        border.width: tile.chosen ? 2 : 1
                        border.color: tile.visualFocus ? ui.accent : tile.chosen ? ui.text : tile.hovered ? ui.muted : ui.surface(.17)
                    }
                    contentItem: Item {
                        Rectangle {
                            width: 26; height: 26; radius: 6; color: tile.tint
                            Glyph {
                                width: 16; height: 16; anchors.centerIn: parent; symbol: "play"
                                ink: ui.luminance(tile.tint) <= .30 ? "white" : "black"
                            }
                        }
                        Rectangle { x: 34; y: 7; width: 56; height: 4; radius: 2; color: tile.foreground; opacity: .65 }
                        Rectangle { x: 34; y: 16; width: 36; height: 4; radius: 2; color: tile.foreground; opacity: .2 }
                        Row {
                            anchors.right: parent.right; y: 8; spacing: 3
                            Rectangle { width: 10; height: 10; radius: 5; color: tile.modelData.light; border.color: Qt.alpha(tile.foreground, .25) }
                            Rectangle { width: 10; height: 10; radius: 5; color: tile.modelData.dark; border.color: Qt.alpha(tile.foreground, .25) }
                        }
                        Text {
                            text: tile.modelData.name; textFormat: Text.PlainText
                            font.pixelSize: 13; font.weight: Font.DemiBold; color: tile.foreground
                            width: parent.width - 22; elide: Text.ElideRight; anchors.bottom: parent.bottom
                        }
                        Rectangle {
                            anchors { right: parent.right; bottom: parent.bottom }
                            width: 13; height: 13; radius: 7; color: tile.chosen ? tile.foreground : "transparent"
                            border.color: tile.foreground; opacity: tile.chosen ? 1 : .25
                            Glyph { anchors.fill: parent; symbol: "tick"; ink: tile.base; visible: tile.chosen }
                        }
                    }
                }
            }
        }
        Item {
            width: parent.width; height: 20
            Row {
                spacing: 8; visible: !page.removing
                SettingsButton { objectName: "editTheme"; text: qsTr("Edit theme…"); onClicked: page.edit(false) }
                SettingsButton { objectName: "duplicateTheme"; text: qsTr("Create new…"); onClicked: page.edit(true) }
            }
            SettingsButton {
                anchors.right: parent.right; text: qsTr("Delete…")
                enabled: !page.builtin; visible: !page.removing
                onClicked: page.removing = true
            }
            Row {
                spacing: 8; visible: page.removing
                SettingsText { text: qsTr("Delete this theme?"); width: implicitWidth }
                SettingsButton { text: qsTr("Cancel"); onClicked: page.removing = false }
                SettingsButton {
                    text: qsTr("Delete")
                    onClicked: {
                        const custom = ui.themes.slice(ui.builtins.length)
                        custom.splice(ui.selected - ui.builtins.length, 1)
                        page.removing = false
                        ui.appearance({custom:custom, selected:0})
                    }
                }
            }
        }
        SettingsText { secondary: true; text: qsTr("Selecting a theme applies it immediately. Customize both palettes before saving.") }
    }
    SettingsCard {
        visible: !page.draft
        SettingsCheck {
            objectName: "themeAppIcon"
            text: qsTr("Match the app icon to the theme")
            checked: ui.themeAppIcon
            onToggled: ui.appearance({themeAppIcon: checked})
        }
        SettingsText {
            secondary: true
            text: Qt.platform.os === "osx"
                ? qsTr("Finder and the Dock keep the theme colors after you quit. Turn this off to restore Mono.")
                : qsTr("Changes the window icon while Player is running. Launchers and pinned shortcuts may keep their own icons.")
        }
    }
    Loader {
        active: !!page.draft; visible: active; width: parent.width
        sourceComponent: SettingsCard {
            id: editor
            property string paletteName: ui.variant
            property var colors: page.draft || ui.themes[ui.selected]
            function update(field, value) {
                let next = Object.assign({}, colors)
                next[field] = value
                page.draft = next
            }
            SettingsText { heading: true; text: qsTr("Theme name") }
            SettingsField {
                objectName: "themeName"; text: editor.colors.name; maximumLength: 60
                Accessible.name: qsTr("Theme name")
                onTextEdited: editor.update("name",text)
            }
            SettingsSegments {
                label: qsTr("Palette"); options: [qsTr("Light"),qsTr("Dark")]
                current: editor.paletteName === "dark" ? 1 : 0
                onChosen: index => editor.paletteName = index ? "dark" : "light"
            }
            Rectangle {
                width: parent.width; height: 80; radius: 8
                color: editor.colors[editor.paletteName]
                readonly property color tint: editor.colors[editor.paletteName + "Accent"]
                Text {
                    x: 16; y: 12; font.pixelSize: 14; color: ui.luminance(parent.color) < .18 ? "white" : "black"
                    width: parent.width - 32; elide: Text.ElideRight; text: editor.colors.name; textFormat: Text.PlainText
                }
                Rectangle {
                    x: 16; y: 38; width: 30; height: 30; radius: 6; color: parent.tint
                    Glyph { anchors.centerIn: parent; width: 18; height: 18; symbol: "play"; ink: ui.luminance(parent.color) <= .3 ? "white" : "black" }
                }
                Rectangle { x: 60; y: 51; width: parent.width - 76; height: 4; radius: 2; color: parent.tint }
            }
            component ColorEntry: Row {
                required property string label
                required property string field
                property alias valid: input.acceptableInput
                spacing: 8
                SettingsText { width: 100; text: parent.label }
                SettingsField {
                    id: input
                    width: 120; text: editor.colors[parent.field]; Accessible.name: parent.label
                    validator: RegularExpressionValidator { regularExpression: /#[0-9a-fA-F]{6}/ }
                    onTextEdited: if (acceptableInput) editor.update(parent.field, text)
                }
                Button {
                    id: swatch
                    width: 28; height: 22
                    Accessible.name: qsTr("Choose %1 color").arg(parent.label)
                    background: Rectangle {
                        radius: 4; color: editor.colors[swatch.parent.field]
                        border.color: swatch.visualFocus ? ui.accent : ui.muted
                    }
                    onClicked: {
                        const picked = shell.pickColor(editor.colors[parent.field])
                        if (picked.length) editor.update(parent.field, picked)
                    }
                }
            }
            ColorEntry { id: accent; label: qsTr("Accent"); field: editor.paletteName + "Accent" }
            ColorEntry { id: background; label: qsTr("Background"); field: editor.paletteName }
            SettingsText { secondary: true; text: qsTr("Click a swatch or enter a color as #RRGGBB. Save applies both palettes.") }
            Row {
                spacing: 8
                SettingsButton { objectName: "cancelTheme"; text: qsTr("Cancel"); onClicked: page.draft = null }
                SettingsButton {
                    objectName: "saveTheme"; text: qsTr("Save"); primary: true
                    enabled: accent.valid && background.valid && editor.colors.name.trim().length > 0
                    onClicked: page.save()
                }
            }
        }
    }
    SettingsButton {
        objectName: "resetAppearance"
        visible: !page.draft; anchors.right: parent.right
        text: qsTr("Reset appearance")
        onClicked: { page.removing = false; ui.appearance({mode:0,selected:0,themeAppIcon:false}) }
    }
}
