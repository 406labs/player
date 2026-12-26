#include "DefaultPlayer.h"
#include <QDateTime>
#include <QSettings>
#include <QtConcurrentRun>

namespace {
constexpr auto never = "defaultPlayer/neverAsk";
constexpr auto nextOffer = "defaultPlayer/nextOffer";
}

bool DefaultPlayer::mayOffer() {
    const QSettings settings;
    return !settings.value(never).toBool()
        && settings.value(nextOffer).toLongLong() <= QDateTime::currentSecsSinceEpoch();
}

void DefaultPlayer::snooze() {
    QSettings().setValue(nextOffer, QDateTime::currentDateTimeUtc().addDays(14).toSecsSinceEpoch());
}

void DefaultPlayer::neverOffer() { QSettings().setValue(never, true); }

DefaultPlayer::DefaultPlayer(System system) : system(std::move(system)) {
    // The offer above History's cards is for video. Query audio when Playback settings
    // or an empty History opens.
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
        else if (system.kind == Kind::Video && !checked) offer = mayOffer();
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
    withdraw();
    emit answered();
}

void DefaultPlayer::withdraw() {
    if (!offer) return;
    offer = false;
    emit changed();
}

void DefaultPlayer::dismiss(bool permanently) {
    if (system.kind != Kind::Video) return;
    if (permanently) neverOffer();
    else snooze();
    offer = false;
    emit changed();
    emit answered();
}

void DefaultPlayer::makeDefault() { makeDefault({}); }

void DefaultPlayer::makeDefault(Completion done) {
    if (!canChange()) return;
    busy = true;
    if (system.kind == Kind::Video) dismiss(false);
    else emit changed();
    system.request(missing, [self = QPointer<DefaultPlayer>(this), done = std::move(done)](bool success) {
        if (!self) return;
        self->failed = !success;
        self->busy = false;
        self->refresh();
        if (done) done(success);
    });
}

DefaultOffer::DefaultOffer(DefaultPlayer &video, DefaultPlayer &audio)
    : videos(video), audios(audio), open(DefaultPlayer::mayOffer()) {
    for (auto *player : {&videos, &audios}) connect(player, &DefaultPlayer::changed, this, &DefaultOffer::update);
    connect(&videos, &DefaultPlayer::answered, this, &DefaultOffer::close);
}

bool DefaultOffer::canChange() const {
    return !videos.checking() && !audios.checking() && (videos.canChange() || audios.canChange());
}

void DefaultOffer::prepare() {
    if (!open || prepared) return;
    prepared = true;
    if (!audios.known()) audios.refresh();
    update();
}

void DefaultOffer::update() {
    // Decide once, when both kinds are known. Later checks can only take a kind away.
    if (prepared && !videos.checking() && !audios.checking()) {
        wantsVideo = videos.canChange() && (wantsVideo || !decided);
        wantsAudio = audios.canChange() && (wantsAudio || !decided);
        decided = true;
    }
    emit changed();
}

void DefaultOffer::shown() {
    if (!offered()) return;
    seen = true;
    DefaultPlayer::snooze();
}

void DefaultOffer::hidden() {
    if (offered() && seen) close();
}

void DefaultOffer::dismiss(bool permanently) {
    if (permanently) DefaultPlayer::neverOffer();
    else DefaultPlayer::snooze();
    close();
}

void DefaultOffer::close() {
    if (!open) return;
    open = false;
    videos.withdraw();
    emit changed();
}

void DefaultOffer::makeDefault() {
    if (!offered() || !canChange()) return;
    dismiss(false);
    if (!videos.canChange()) return audios.makeDefault();
    // The Mac asks about each type. Declining one ends the questions for both kinds, and keeps
    // what was accepted. Playback settings offers the rest.
    videos.makeDefault([self = QPointer<DefaultOffer>(this)](bool success) {
        if (self && success && !self->videos.opensSettings()) self->audios.makeDefault();
    });
}
