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
        if (!player.paused) {
            QScopedValueRollback own(exempt, true);
            player.seekTo(range.start, false, false);
        }
        notify(tr("Looping %1–%2").arg(clock(range.start), clock(range.end)), tr("Looping"));
        break;
    case LoopRange::Stage::Off:
        release();
        notify(tr("Loop cleared"), tr("Loop cleared"));
        break;
    }
}

void ABLoop::apply() {
    // mpv treats a lone start as a loop to the end of the file, so both ends go together.
    if (owner && owner != player.handle()) release();
    owner = player.handle();
    for (const auto &[name, value] : {std::pair{"ab-loop-a", range.start}, {"ab-loop-b", range.end}})
        mpv_set_property_string(owner, name, QByteArray::number(value, 'g', 15).constData());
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
    if (player.position >= range.start - LoopRange::slack && player.position <= range.end + LoopRange::slack) return;
    QScopedValueRollback own(exempt, true);
    player.seekTo(range.start, false, false);
}

void ABLoop::judge(double target) {
    if (exempt || !active() || range.keeps(target)) return;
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
