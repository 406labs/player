import CAdwaita
import CGtk4

/// The keyboard shortcuts window, built from the command catalog. Esc or the same keys close it.
final class ShortcutsDialog {
    struct Row: Equatable {
        let title: String
        let keys: String
    }

    struct Section: Equatable {
        let title: String
        let rows: [Row]
    }

    /// The groups in the left column; the others fill the right, as on macOS.
    static let leftColumn = [PlayerCommand.Group.playback, .files, .bookmarks].map(\.rawValue)
    static let note = "Timing adjustments are 0.1 seconds."

    /// One section per group, with a row for each command that carries help.
    static func sections(from commands: [PlayerCommand] = PlayerCommands.all) -> [Section] {
        PlayerCommand.Group.allCases.map { group in
            Section(title: group.rawValue, rows: commands.filter { $0.group == group }.compactMap(\.help).map {
                Row(title: $0.title, keys: display($0.keys))
            })
        }
    }

    /// Alternatives are listed with a middle dot between them. A leading comma is the comma key itself.
    private static func display(_ keys: String) -> String {
        var parts: [String] = []
        var current = ""
        var index = keys.startIndex
        while index < keys.endIndex {
            if keys[index...].hasPrefix(", "), !current.isEmpty {
                parts.append(current)
                current = ""
                index = keys.index(index, offsetBy: 2)
            } else {
                current.append(keys[index])
                index = keys.index(after: index)
            }
        }
        parts.append(current)
        return parts.joined(separator: " \u{00B7} ")
    }

    private let dialog: UnsafeMutablePointer<AdwDialog>

    init(onClosed: @escaping () -> Void) {
        dialog = adw_dialog_new()
        adw_dialog_set_title(dialog, "Keyboard Shortcuts")
        adw_dialog_set_content_width(dialog, 720)
        adw_dialog_set_content_height(dialog, 560)

        let sections = Self.sections()
        let left = sections.filter { Self.leftColumn.contains($0.title) }
        let right = sections.filter { !Self.leftColumn.contains($0.title) }
        let columns = UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 32, [Self.column(left), Self.column(right)])
        gtk_box_set_homogeneous(cast(columns), 1)
        let note = UI.label(Self.note, classes: ["dim-label"])
        gtk_label_set_xalign(cast(note), 0)
        let content = UI.box(GTK_ORIENTATION_VERTICAL, spacing: 24, [columns, note])
        gtk_widget_set_margin_top(content, 12)
        gtk_widget_set_margin_bottom(content, 24)
        gtk_widget_set_margin_start(content, 24)
        gtk_widget_set_margin_end(content, 24)

        let scroller = gtk_scrolled_window_new()!
        gtk_scrolled_window_set_child(cast(scroller), content)
        gtk_scrolled_window_set_policy(cast(scroller), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC)
        let toolbar = adw_toolbar_view_new()!
        adw_toolbar_view_add_top_bar(cast(toolbar), adw_header_bar_new())
        adw_toolbar_view_set_content(cast(toolbar), scroller)
        adw_dialog_set_child(dialog, toolbar)

        // Keys never reach the window while a dialog is up, so the dialog closes itself on them.
        let controller = gtk_shortcut_controller_new()
        gtk_event_controller_set_propagation_phase(controller, GTK_PHASE_CAPTURE)
        for trigger in PlayerCommands.command("shortcuts")?.triggers ?? [] {
            addShortcut(controller, trigger) { [weak self] in self?.close(); return true }
        }
        gtk_widget_add_controller(cast(dialog), controller)
        onSignal(raw(dialog), "closed", onClosed)
    }

    func present(in window: Widget) { adw_dialog_present(dialog, window) }

    func close() { adw_dialog_force_close(dialog) }

    private static func column(_ sections: [Section]) -> Widget {
        let column = UI.box(GTK_ORIENTATION_VERTICAL, spacing: 24, sections.map(Self.section))
        gtk_widget_set_valign(column, GTK_ALIGN_START)
        return column
    }

    private static func section(_ section: Section) -> Widget {
        let heading = UI.label(section.title, classes: ["heading", "accent"])
        gtk_label_set_xalign(cast(heading), 0)
        let box = UI.box(GTK_ORIENTATION_VERTICAL, spacing: 8, [heading])
        for row in section.rows {
            let title = UI.label(row.title)
            gtk_label_set_xalign(cast(title), 0)
            gtk_widget_set_hexpand(title, 1)
            let keys = UI.label(row.keys, classes: ["dim-label", "monospace"])
            gtk_label_set_xalign(cast(keys), 1)
            UI.append(box, UI.box(GTK_ORIENTATION_HORIZONTAL, spacing: 12, [title, keys]))
        }
        return box
    }
}
