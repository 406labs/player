import CAdwaita
import CGtk4
import PlayerCore
import PlayerPresentation

/// Jump to time, bookmark a time and edit a bookmark: a time field, an optional label and an inline error.
/// An alert dialog closes on any response, so the confirm response stays disabled while the time is invalid.
final class TimeDialog {
    private let dialog: UnsafeMutablePointer<AdwDialog>
    private let model: PlayerModel
    private var entry: TimeEntry
    private let timeField: Widget
    private let errorLabel: Widget
    private static let confirm = "confirm"

    init(model: PlayerModel, bookmarking: Bool, onClosed: @escaping () -> Void) {
        self.model = model
        entry = TimeEntry(model: model, bookmarking: bookmarking)
        dialog = adw_alert_dialog_new(entry.title, "Duration: \(clockTime(model.duration))")
        adw_alert_dialog_add_response(cast(dialog), "cancel", "Cancel")
        adw_alert_dialog_add_response(cast(dialog), Self.confirm, entry.actionTitle)
        adw_alert_dialog_set_response_appearance(cast(dialog), Self.confirm, ADW_RESPONSE_SUGGESTED)
        adw_alert_dialog_set_default_response(cast(dialog), Self.confirm)
        adw_alert_dialog_set_close_response(cast(dialog), "cancel")

        timeField = gtk_entry_new()
        gtk_entry_set_placeholder_text(cast(timeField), "hh:mm:ss, mm:ss or seconds")
        gtk_editable_set_text(cast(timeField), entry.time)
        UI.setAccessibleLabel(timeField, bookmarking ? "Time to bookmark" : "Time to jump to")
        errorLabel = UI.label("", classes: ["error", "caption"])
        gtk_label_set_wrap(cast(errorLabel), 1)
        gtk_label_set_xalign(cast(errorLabel), 0)
        let box = UI.box(GTK_ORIENTATION_VERTICAL, spacing: 8, [timeField])
        if entry.showsLabel {
            let labelField = gtk_entry_new()!
            gtk_entry_set_placeholder_text(cast(labelField), "Label (optional)")
            gtk_editable_set_text(cast(labelField), entry.label)
            UI.setAccessibleLabel(labelField, "Bookmark label")
            onSignal(raw(labelField), "changed") { [weak self] in
                self?.entry.label = String(cString: gtk_editable_get_text(cast(labelField)))
            }
            onSignal(raw(labelField), "activate") { [weak self] in self?.submit() }
            UI.append(box, labelField)
        }
        UI.append(box, errorLabel)
        adw_alert_dialog_set_extra_child(cast(dialog), box)

        onSignal(raw(timeField), "changed") { [weak self] in
            guard let self else { return }
            self.entry.time = String(cString: gtk_editable_get_text(cast(self.timeField)))
            self.validate()
        }
        onSignal(raw(timeField), "activate") { [weak self] in self?.submit() }
        onPointerSignal(raw(dialog), "response") { [weak self] response in
            guard let self, let response, String(cString: response.assumingMemoryBound(to: CChar.self)) == Self.confirm else { return }
            _ = self.entry.apply(to: self.model)
        }
        onSignal(raw(dialog), "closed", onClosed)
        validate()
    }

    func present(in window: Widget) {
        adw_dialog_present(dialog, window)
        adw_dialog_set_focus(dialog, timeField)
        gtk_editable_select_region(cast(timeField), 0, -1)
    }

    func close() { adw_dialog_force_close(dialog) }

    /// An empty field shows no error yet, but still can't be confirmed.
    private func validate() {
        let valid = entry.seconds(within: model.duration) != nil
        adw_alert_dialog_set_response_enabled(cast(dialog), Self.confirm, valid ? 1 : 0)
        let message = valid || entry.time.isEmpty ? nil : entry.error(duration: model.duration)
        gtk_label_set_text(cast(errorLabel), message ?? "")
        gtk_widget_set_visible(errorLabel, message == nil ? 0 : 1)
    }

    /// Enter confirms only what the confirm response would accept.
    private func submit() {
        guard entry.seconds(within: model.duration) != nil else { return }
        _ = entry.apply(to: model)
        close()
    }
}
