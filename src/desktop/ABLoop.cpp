#include "ABLoop.h"
#include "Playback.h"
#include <QScopedValueRollback>
#include <QTimer>

ABLoop::ABLoop(Playback &p) : QObject(&p), player(p) {
    connect(&p, &Playback::mediaChanging, this, &ABLoop::reset);
}

double ABLoop::now() const {
    double time = 0;
    if (player.seekInProgress() || mpv_get_property(player.handle(), "time-pos", MPV_FORMAT_DOUBLE, &time) < 0)
        return player.position;
    return qBound(0., time, player.duration);
}

void ABLoop::notify(const QString &text, const QString &brief) {
    shortNotice = brief;
    emit changed();
    emit player.indicatorRequested("loop", text, -1);
}

void ABLoop::cycle() {
    if (!player.loaded || player.duration <= 0 || player.clipEditing) return;
    const auto clock = [this](double time) { return player.navigation.timestamp(time); };
    const double time = now();
    if (!range.cycle(time)) return notify(tr("Choose an end after the loop start"), tr("End after start"));
    switch (range.stage) {
    case LoopRange::Stage::Pending:
        notify(tr("Loop start · %1").arg(clock(range.start)), tr("Loop %1").arg(clock(range.start)));
        break;
    case LoopRange::Stage::Looping:
        apply();
        // mpv loops only when playback crosses the end, which it already has by now.
        if (!player.paused) player.seekTo(range.start, false, false);
        notify(tr("Looping %1–%2").arg(clock(range.start), clock(range.end)), tr("Looping"));
        break;
    case LoopRange::Stage::Off:
        release();
        resume(time);
        notify(tr("Loop cleared"), tr("Loop cleared"));
        break;
    }
}

void ABLoop::apply() {
    // mpv treats a lone start as a loop to the end of the file, so both ends go together.
    if (owner && owner != player.handle()) release();
    owner = player.handle();
    // Exact doubles, so an end read from the playhead is never rounded to just before it.
    for (auto [name, value] : {std::pair{"ab-loop-a", range.start}, {"ab-loop-b", range.end}})
        mpv_set_property(owner, name, MPV_FORMAT_DOUBLE, &value);
    // mpv returns to the start without Player, with the equalizer as last written.
    player.commitEqualizer();
}

void ABLoop::release() {
    if (!owner) return;
    for (const char *name : {"ab-loop-a", "ab-loop-b"}) mpv_set_property_string(owner, name, "no");
    owner = nullptr;
}

void ABLoop::grab(bool atEnd) {
    if (!looping()) return;
    draggingEnd = atEnd;
    pressed = atEnd ? range.end : range.start;
}

void ABLoop::drag(double pixels) {
    if (!looping() || pressed < 0) return;
    range.adjust(draggingEnd, LoopRange::dragged(pressed, pixels), player.duration);
    apply();
    emit changed();
}

void ABLoop::finishAdjust() {
    pressed = -1;
    if (!looping()) return;
    // mpv loops only when playback crosses the end, so a playhead left outside would run on.
    const double time = now();
    if (range.keeps(time)) resume(time);
    else player.seekTo(range.start, false, false);
}

void ABLoop::resume(double time) {
    // mpv stops the audio at the loop's end a little before the picture gets there, and only a
    // seek starts it again once the end has moved or gone. This one lands where playback is, so a
    // sleep timer's fade carries on as it was.
    QScopedValueRollback keep(player.keepingSleepFade, true);
    // The seek that began the loop can count as underway after it has landed and the audio has ended
    // again. It went to the same place, and seekTo() would take this one for a repeat of it.
    player.seekTimeout.stop();
    player.seekTo(time, false, false);
}

void ABLoop::leave() {
    const bool running = looping();
    const double time = now();
    reset();
    if (running) resume(time);
}

void ABLoop::judge(double target) {
    if (!active() || range.keeps(target)) return;
    release();
    range.clear();
    shortNotice = tr("Loop cleared");
    emit changed();
    // The seek's own card comes first, so this one is what stays on screen.
    QTimer::singleShot(0, this, [this] { emit player.indicatorRequested("loop", tr("Loop cleared"), -1); });
}

void ABLoop::reset() {
    if (!active() && !owner) return;
    release();
    range.clear();
    emit changed();
}
