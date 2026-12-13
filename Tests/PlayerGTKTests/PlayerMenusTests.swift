import CGtk4
import Foundation
import Testing
import PlayerCore
import PlayerPresentation
@testable import PlayerGTK

/// One menu entry as GTK reads it from the model.
private struct Item {
    var label: String?
    var action: String?
    var target: String?
    var accel: String?
    /// A submenu's sections.
    var submenu: [[Item]]?
}

/// Reads a menu whose top level, like each submenu, is a list of sections.
private func sections(of menu: UnsafeMutablePointer<GMenuModel>) -> [[Item]] {
    (0..<g_menu_model_get_n_items(menu)).compactMap { index in
        guard let section = g_menu_model_get_item_link(menu, index, "section") else { return nil }
        defer { g_object_unref(gpointer(section)) }
        return items(of: section)
    }
}

private func items(of menu: UnsafeMutablePointer<GMenuModel>) -> [Item] {
    (0..<g_menu_model_get_n_items(menu)).map { index in
        func text(_ name: String) -> String? {
            guard let value = g_menu_model_get_item_attribute_value(menu, index, name, nil) else { return nil }
            defer { g_variant_unref(value) }
            if String(cString: g_variant_get_type_string(value)) == "s" { return String(cString: g_variant_get_string(value, nil)) }
            let printed = g_variant_print(value, 0)!
            defer { g_free(printed) }
            return String(cString: printed)
        }
        var item = Item(label: text("label"), action: text("action"), target: text("target"), accel: text("accel"))
        if let submenu = g_menu_model_get_item_link(menu, index, "submenu") {
            item.submenu = sections(of: submenu)
            g_object_unref(gpointer(submenu))
        }
        return item
    }
}

private func menu(_ model: PlayerModel) -> [[Item]] {
    let menu = PlayerMenus.menu(for: model)
    defer { g_object_unref(gpointer(menu)) }
    return sections(of: UnsafeMutablePointer(menu))
}

struct PlayerMenusTests {
    @Test func menusCarryTheMacMenuBarCommandsLinuxHas() throws {
        let player = try LoadedPlayer()
        let commands = menu(player.model).map { $0.filter { $0.submenu == nil }.compactMap(\.action) }
        #expect(commands == [
            ["win.open", "win.open-subtitles", "win.subtitle-timing", "win.visual-subtitle-sync", "win.show-in-files", "win.export-clip",
             "win.clip-between-bookmarks", "win.history", "win.episodes", "win.close-window"],
            ["win.jump-to-time", "win.skip-segment", "win.dismiss-intro", "win.dismiss-outro", "win.previous-frame", "win.next-frame",
             "win.mark-clip-start", "win.mark-clip-end", "win.fullscreen"],
            ["win.add-bookmark", "win.bookmark-time", "win.remove-bookmark", "win.previous-bookmark", "win.next-bookmark"],
            ["win.previous-chapter", "win.next-chapter"],
            [],
            ["win.settings", "win.shortcuts", "win.quit"]
        ])
    }

    @Test func itemsShowTheCatalogTitleAndFirstKey() throws {
        let player = try LoadedPlayer()
        let items = menu(player.model).flatMap { $0 }.filter { $0.submenu == nil }
        #expect(!items.isEmpty)
        for item in items {
            let command = PlayerCommands.all.first { $0.actionName == item.action }
            #expect(command != nil, "\(item.action ?? "")")
            #expect(item.label == command?.title(for: player.model))
            #expect(item.accel == command?.triggers.first)
        }
        #expect(items.first { $0.action == "win.show-in-files" }?.accel == "<Control>r")
    }

    @Test func dismissItemsReadRestoreWhileDismissed() throws {
        let player = try LoadedPlayer()
        func label(_ action: String) -> String? {
            menu(player.model)[1].first { $0.action == "win.\(action)" }?.label
        }
        #expect(label("skip-segment") == "Skip Intro or Outro")
        #expect(label("dismiss-intro") == "Dismiss Intro")
        #expect(label("dismiss-outro") == "Dismiss Outro")
        player.force(intro: IntroInterval(start: 70, end: 160), outro: IntroInterval(start: 1_300, end: 1_380))
        player.model.dismissIntro()
        #expect(label("dismiss-intro") == "Restore Intro Detection")
        #expect(label("dismiss-outro") == "Dismiss Outro")
        player.model.dismissOutro()
        #expect(label("dismiss-outro") == "Restore Outro Detection")
        player.model.detectIntro(reset: true)
        #expect(label("dismiss-intro") == "Dismiss Intro")
    }

    @Test func bookmarksAreListedInTimeOrder() throws {
        let player = try LoadedPlayer()
        for time in [900.0, 300, 600] { player.model.addBookmark(at: time) }
        let bookmarks = menu(player.model)[2].last
        #expect(bookmarks?.label == "Bookmarks")
        let list = bookmarks?.submenu?.first ?? []
        let expected = player.model.bookmarkList.items.map(player.model.bookmarkTitle)
        #expect(expected.count == 3)
        #expect(list.map(\.label) == expected)
        #expect(list.map(\.action) == Array(repeating: "win.\(PlayerMenus.bookmarkAction)", count: 3))
        #expect(list.map(\.target) == ["300.0", "600.0", "900.0"])
        #expect(bookmarks?.submenu?.last?.map(\.action) == ["win.remove-all-bookmarks", "win.restore-bookmarks"])
    }

    @Test func withoutChaptersThereIsNoListAndNavigationIsOff() throws {
        let player = try LoadedPlayer()
        let chapters = menu(player.model)[3]
        #expect(chapters.allSatisfy { $0.submenu == nil })
        for item in chapters {
            #expect(PlayerCommands.all.first { $0.actionName == item.action }?.isAvailable(player.model) == false)
        }
    }

    @Test func chaptersAreListedWithTheirTimes() throws {
        let player = try LoadedPlayer(chapters: [["time": 0.0, "title": "Opening"], ["time": 900.0, "title": "Part B"]])
        let chapters = menu(player.model)[3].last
        #expect(chapters?.label == "Chapters")
        let list = chapters?.submenu?.first ?? []
        #expect(list.map(\.label) == ["0:00  Opening", "15:00  Part B"])
        #expect(list.map(\.target) == ["0.0", "900.0"])
        #expect(list.map(\.action) == Array(repeating: "win.\(PlayerMenus.chapterAction)", count: 2))
    }

    @Test func whenAFileFinishesOffersEachBehavior() throws {
        let player = try LoadedPlayer()
        let choice = menu(player.model)[4].first
        #expect(choice?.label == "When a File Finishes")
        let options = choice?.submenu?.first ?? []
        #expect(options.map(\.label) == NextFileBehavior.allCases.map(\.title))
        #expect(options.map(\.target) == NextFileBehavior.allCases.map(\.rawValue))
        #expect(options.allSatisfy { $0.action == "win.\(PlayerMenus.nextFileAction)" })
    }

    @Test func listActionsGoToTheChosenBookmarkOrChapter() throws {
        let player = try LoadedPlayer(chapters: [["time": 0.0, "title": "Opening"], ["time": 900.0, "title": "Part B"]])
        player.model.addBookmark(at: 300)
        let group = g_simple_action_group_new()!
        defer { g_object_unref(gpointer(group)) }
        PlayerMenus.installActions(on: OpaquePointer(group), model: player.model)
        g_action_group_activate_action(OpaquePointer(group), PlayerMenus.chapterAction, g_variant_new_double(900))
        #expect(player.model.position == 900)
        g_action_group_activate_action(OpaquePointer(group), PlayerMenus.bookmarkAction, g_variant_new_double(300))
        #expect(player.model.position == 300)
    }

    @Test func choosingReturnToHistoryIsStored() throws {
        let player = try LoadedPlayer()
        let group = g_simple_action_group_new()!
        defer { g_object_unref(gpointer(group)) }
        let action = PlayerMenus.installActions(on: OpaquePointer(group), model: player.model)
        g_action_group_activate_action(OpaquePointer(group), PlayerMenus.nextFileAction, g_variant_new_string("history"))
        #expect(player.model.settings.nextFileBehavior == .history)
        let state = g_action_get_state(action)!
        defer { g_variant_unref(state) }
        #expect(String(cString: g_variant_get_string(state, nil)) == "history")
        #expect(PlaybackPreferences(defaults: player.defaults).nextFileBehavior == .history)
    }

    @Test func theMenuChoiceAndTheStoredBehaviorFollowEachOther() throws {
        let player = try LoadedPlayer()
        let group = g_simple_action_group_new()!
        defer { g_object_unref(gpointer(group)) }
        let action = PlayerMenus.installActions(on: OpaquePointer(group), model: player.model)
        PlayerMenus.followNextFileBehavior(action, of: player.settings, bridge: ObservationBridge(scheduler: player.scheduler))
        func state() -> String {
            let state = g_action_get_state(action)!
            defer { g_variant_unref(state) }
            return String(cString: g_variant_get_string(state, nil))
        }
        // Chosen elsewhere, such as in Settings, the menu shows it.
        player.settings.nextFileBehavior = .always
        player.scheduler.advance(by: 0)
        #expect(state() == "always")
        player.settings.resetPlayback()
        player.scheduler.advance(by: 0)
        #expect(state() == "ask")
        // Chosen in the menu, the setting changes.
        g_action_group_activate_action(OpaquePointer(group), PlayerMenus.nextFileAction, g_variant_new_string("never"))
        #expect(player.settings.nextFileBehavior == .never)
        player.scheduler.advance(by: 0)
        #expect(state() == "never")
    }
}
