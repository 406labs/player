#include "SleepTimer.h"
#include <QtGlobal>

namespace {
constexpr int minutes[] = {0, 15, 30, 45, 60, 90};
constexpr int extraMinutes = 15;
}

SleepTimer::SleepTimer(QObject *parent) : QObject(parent) {
    monotonic.start();
    clock = [this] { return monotonic.elapsed(); };
    connect(&tick, &QTimer::timeout, this, &SleepTimer::update);
    setMinute(minuteLength);
}

void SleepTimer::setMinute(int milliseconds) {
    if (milliseconds <= 0) return;
    minuteLength = milliseconds;
    // Once a second for real minutes, and as often for a shortened one.
    tick.setInterval(qBound(10, minuteLength / 60, 1000));
}

QStringList SleepTimer::options() const {
    return {tr("Off"), tr("15 min"), tr("30 min"), tr("45 min"), tr("60 min"), tr("90 min"),
            tr("After this episode"), tr("After 2 episodes"), tr("After 3 episodes"), tr("At end of folder")};
}

qint64 SleepTimer::left() const { return qMax<qint64>(0, deadline - clock()); }

QString SleepTimer::remaining() const {
    if (countsMinutes()) {
        const qint64 rest = left();
        if (fired || rest < minuteLength) return tr("< 1 min left");
        return tr("%1 min left").arg((rest + minuteLength - 1) / minuteLength);
    }
    if (chosen == Folder) return following >= 0 && !advancing ? tr("%1 left").arg(following + 1) : QString();
    if (countsFiles()) return tr("%1 left").arg(files);
    return {};
}

QString SleepTimer::label(int index) const {
    const auto names = options();
    if (index < 0 || index >= names.size()) return {};
    const auto rest = index == chosen ? remaining() : QString();
    return rest.isEmpty() ? names[index] : names[index] + " · " + rest;
}

QString SleepTimer::warningText() const {
    return countsFiles() ? tr("Stopping after this episode") : tr("Stopping in 1 min");
}

QString SleepTimer::countdown() const {
    if (!warned) return {};
    const qint64 seconds = ((countsMinutes() ? left() : qint64(timeLeft)) + 999) / 1000;
    return QString::number(seconds / 60) + ':' + QString::number(seconds % 60).rightJustified(2, '0');
}

bool SleepTimer::canExtend() const {
    if (countsMinutes()) return !fired;
    // One more file needs a file to play.
    return countsFiles() && stopsAfterThisFile() && following > 0;
}

QString SleepTimer::extendText() const { return countsFiles() ? tr("+1 episode") : tr("+15 min"); }

bool SleepTimer::stopsAfterThisFile() const {
    if (!countsFiles() || advancing) return false;
    if (following == 0) return true;
    return chosen != Folder && files <= 1;
}

void SleepTimer::start(int index) {
    chosen = index;
    fired = advancing = false;
    if (countsMinutes()) {
        deadline = clock() + qint64(minutes[index]) * minuteLength;
        tick.start();
    } else {
        tick.stop();
        files = index == Folder ? 0 : index - Episodes1 + 1;
    }
}

void SleepTimer::choose(int index) {
    if (index <= Off || index > Folder) { cancel(); return; }
    start(index);
    refresh();
    emit announced(tr("Sleep timer · %1").arg(options()[index]));
}

void SleepTimer::extend() {
    if (!canExtend()) return;
    if (countsMinutes()) deadline += qint64(extraMinutes) * minuteLength;
    else ++files;
    refresh();
    emit announced(tr("Sleep timer · %1").arg(remaining()));
}

void SleepTimer::clear() {
    if (!active()) return;
    tick.stop();
    chosen = Off;
    fired = advancing = false;
    refresh();
}

void SleepTimer::cancel() {
    const bool was = active();
    clear();
    if (was) emit announced(tr("Sleep timer off"));
}

void SleepTimer::end() {
    if (!active()) return;
    clear();
    emit announced(tr("Sleep timer ended"));
}

void SleepTimer::setPlaying(bool value) {
    if (playing == value) return;
    playing = value;
    refresh();
}

void SleepTimer::setFollowing(int count) {
    if (following == count) return;
    following = count;
    refresh();
}

void SleepTimer::setTimeLeft(double milliseconds) {
    timeLeft = milliseconds;
    if (countsFiles()) refresh();
}

void SleepTimer::fileChanged() {
    advancing = false;
    following = -1;
    timeLeft = -1;
    refresh();
}

bool SleepTimer::finishFile() {
    if (!countsFiles()) return false;
    if (stopsAfterThisFile()) return true;
    if (chosen != Folder) --files;
    // Until the next file opens, this one keeps loading what follows.
    advancing = true;
    refresh();
    return false;
}

void SleepTimer::update() {
    if (countsMinutes() && !fired && left() == 0) {
        fired = true;
        tick.stop();
        refresh();
        emit expired();
        return;
    }
    refresh();
}

void SleepTimer::refresh() {
    if (countsMinutes()) warned = !fired && playing && left() <= minuteLength;
    else warned = stopsAfterThisFile() && timeLeft >= 0 && timeLeft <= minuteLength;
    const auto state = QString::number(chosen) + remaining() + countdown() +
                       QString::number(canExtend()) + QString::number(stopsAfterThisFile());
    if (state == shown) return;
    shown = state;
    emit changed();
}
