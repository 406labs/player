import CGtk4
import PlayerPresentation

/// The header bar's main menu and the video's context menu: the macOS menu-bar commands Linux has,
/// the file's bookmarks and chapters, and the choice of what follows a finished file.
/// The intro and outro dismiss items read "Restore … Detection" while dismissed, so the menu is rebuilt when that changes.
/// Items show their first key through the display-only "accel" attribute; keys themselves go through the window's shortcuts.
enum PlayerMenus {
    /// Window actions beside the catalog's: a bookmark's or chapter's time, and a `NextFileBehavior` raw value.
    static let bookmarkAction = "go-to-bookmark", chapterAction = "go-to-chapter", nextFileAction = "next-file-behavior"

    private static let file = ["open", "open-subtitles", "subtitle-timing", "visual-subtitle-sync", "show-in-files", "export-clip",
                               "clip-between-bookmarks", "history", "episodes", "close-window"]
    private static let playback = ["jump-to-time", "skip-segment", "dismiss-intro", "dismiss-outro", "previous-frame", "next-frame",
                                   "mark-clip-start", "mark-clip-end", "fullscreen"]
    private static let bookmarks = ["add-bookmark", "bookmark-time", "remove-bookmark", "previous-bookmark", "next-bookmark"]
    private static let chapters = ["previous-chapter", "next-chapter"]
    private static let help = ["settings", "shortcuts", "quit"]

    /// A new menu for the model's current bookmarks, chapters and dismissed segments. The caller owns it.
    static func menu(for model: PlayerModel) -> OpaquePointer {
        let menu = g_menu_new()!
        section(of: menu) { part in commands(file, in: part, model: model) }
        section(of: menu) { part in commands(playback, in: part, model: model) }
        section(of: menu) { part in
            commands(bookmarks, in: part, model: model)
            submenu("Bookmarks", of: part) { list in
                section(of: list) { items in
                    for bookmark in model.bookmarkList.items {
                        item(model.bookmarkTitle(bookmark), action: bookmarkAction, target: g_variant_new_double(bookmark.time), in: items)
                    }
                }
                section(of: list) { part in commands(["remove-all-bookmarks", "restore-bookmarks"], in: part, model: model) }
            }
        }
        section(of: menu) { part in
            commands(chapters, in: part, model: model)
            guard !model.chapters.isEmpty else { return }
            submenu("Chapters", of: part) { list in
                section(of: list) { items in
                    for chapter in model.chapters {
                        item("\(clockTime(chapter.time))  \(chapter.title)", action: chapterAction,
                             target: g_variant_new_double(chapter.time), in: items)
                    }
                }
            }
        }
        section(of: menu) { part in
            submenu("When a File Finishes", of: part) { choices in
                section(of: choices) { items in
                    for behavior in NextFileBehavior.allCases {
                        item(behavior.title, action: nextFileAction, target: g_variant_new_string(behavior.rawValue), in: items)
                    }
                }
            }
        }
        section(of: menu) { part in commands(help, in: part, model: model) }
        return menu
    }

    /// Adds the list and choice actions to `map`. Returns the next-file action, which `map` owns.
    @discardableResult
    static func installActions(on map: OpaquePointer, model: PlayerModel) -> OpaquePointer {
        let time = g_variant_type_new("d")
        defer { g_variant_type_free(time) }
        let seeks: [(String, (PlayerModel, Double) -> Void)] = [
            (bookmarkAction, { model, time in model.jumpToBookmark(time) }),
            (chapterAction, { model, time in
                guard model.hasChapters else { return }
                model.seek(time); model.save()
            })
        ]
        for (name, run) in seeks {
            addAction(name, parameterType: time, to: map) { [weak model] parameter in
                guard let model, let parameter else { return }
                run(model, g_variant_get_double(OpaquePointer(parameter)))
            }
        }

        let text = g_variant_type_new("s")
        defer { g_variant_type_free(text) }
        let nextFile = g_simple_action_new_stateful(nextFileAction, text, g_variant_new_string(model.settings.nextFileBehavior.rawValue))!
        onPointerSignal(raw(nextFile), "change-state") { [weak model] value in
            guard let model, let value,
                  let behavior = NextFileBehavior(rawValue: String(cString: g_variant_get_string(OpaquePointer(value), nil))) else { return }
            model.settings.nextFileBehavior = behavior
            g_simple_action_set_state(nextFile, OpaquePointer(value))
        }
        g_action_map_add_action(map, nextFile)
        g_object_unref(gpointer(nextFile))
        return nextFile
    }

    /// Keeps the next-file action's state on the stored behavior when something else, such as Settings, changes it.
    static func followNextFileBehavior(_ action: OpaquePointer, of preferences: PlaybackPreferences, bridge: ObservationBridge) {
        let held = HeldObject(action)
        bridge.bind({ [weak preferences] in preferences?.nextFileBehavior }) { behavior in
            guard let behavior else { return }
            g_simple_action_set_state(held.pointer, g_variant_new_string(behavior.rawValue))
        }
    }

    /// A GObject reference that lives as long as the closure holding it.
    private final class HeldObject {
        let pointer: OpaquePointer
        init(_ pointer: OpaquePointer) { self.pointer = pointer; g_object_ref(gpointer(pointer)) }
        deinit { g_object_unref(gpointer(pointer)) }
    }

    private static func section(of menu: OpaquePointer, _ build: (OpaquePointer) -> Void) {
        let section = g_menu_new()!
        build(section)
        g_menu_append_section(menu, nil, UnsafeMutablePointer(section))
        g_object_unref(gpointer(section))
    }

    private static func submenu(_ title: String, of menu: OpaquePointer, _ build: (OpaquePointer) -> Void) {
        let submenu = g_menu_new()!
        build(submenu)
        g_menu_append_submenu(menu, title, UnsafeMutablePointer(submenu))
        g_object_unref(gpointer(submenu))
    }

    private static func commands(_ ids: [String], in menu: OpaquePointer, model: PlayerModel) {
        for command in ids.compactMap(PlayerCommands.command) {
            let item = g_menu_item_new(command.title(for: model), command.actionName)!
            if let key = command.triggers.first { g_menu_item_set_attribute_value(item, "accel", g_variant_new_string(key)) }
            g_menu_append_item(menu, item)
            g_object_unref(gpointer(item))
        }
    }

    private static func item(_ title: String, action: String, target: OpaquePointer?, in menu: OpaquePointer) {
        let item = g_menu_item_new(title, nil)!
        g_menu_item_set_action_and_target_value(item, "win.\(action)", target)
        g_menu_append_item(menu, item)
        g_object_unref(gpointer(item))
    }
}
