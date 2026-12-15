#include "DefaultPlayer.h"
#include <QDateTime>
#include <QPointer>
#include <QSettings>
#include <QtConcurrentRun>

namespace {
constexpr auto never = "defaultPlayer/neverAsk";
constexpr auto nextOffer = "defaultPlayer/nextOffer";

void snooze() {
    QSettings().setValue(nextOffer, QDateTime::currentDateTimeUtc().addDays(14).toSecsSinceEpoch());
}
}

DefaultPlayer::DefaultPlayer(System system) : system(std::move(system)) {
    // Only video has a History offer. Query audio when Playback settings opens.
    if (this->system.kind == Kind::Video) refresh();
}

QString DefaultPlayer::status() const {
    if (system.types.isEmpty()) return tr("Unavailable in this copy of Player");
    if (busy) return tr("Checking…");
    if (!checked) return tr("Couldn’t check defaults");
    if (missing.isEmpty()) return tr("Yes");
    if (failed) return tr("Some file types are still assigned to other apps");
    return tr("No");
}

void DefaultPlayer::refresh() {
    if (busy || system.types.isEmpty()) return;
    busy = true;
    emit changed();
    QtConcurrent::run([types = system.types, opens = system.opens]() -> std::optional<QStringList> {
        QStringList others;
        for (const auto &type : types) {
            const auto ours = opens(type);
            if (!ours) return std::nullopt;
            if (!*ours) others << type;
        }
        return others;
    }).then(this, [this](std::optional<QStringList> result) {
        busy = false;
        missing = result.value_or(QStringList{});
        if (missing.isEmpty()) offer = false;
        else if (system.kind == Kind::Video && !checked) {
            const QSettings settings;
            offer = !settings.value(never).toBool()
                && settings.value(nextOffer).toLongLong() <= QDateTime::currentSecsSinceEpoch();
        }
        checked = result.has_value();
        emit changed();
    });
}

void DefaultPlayer::shown() {
    // Count only an actual impression on History, never a launch straight into a file.
    if (!offer) return;
    seen = true;
    snooze();
}

void DefaultPlayer::hidden() {
    if (!offer || !seen) return;
    offer = false;
    emit changed();
}

void DefaultPlayer::dismiss(bool permanently) {
    if (system.kind != Kind::Video) return;
    if (permanently) QSettings().setValue(never, true);
    else snooze();
    offer = false;
    emit changed();
}

void DefaultPlayer::makeDefault() {
    if (!canChange()) return;
    busy = true;
    if (system.kind == Kind::Video) dismiss(false);
    else emit changed();
    system.request(missing, [self = QPointer<DefaultPlayer>(this)](bool success) {
        if (!self) return;
        self->failed = !success;
        self->busy = false;
        self->refresh();
    });
}
