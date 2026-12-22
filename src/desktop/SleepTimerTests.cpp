#include "SleepTimer.h"
#include <QCoreApplication>
#include <QDebug>

#define CHECK(test, ...) do { if (!(test)) { qCritical() << __LINE__ << #test __VA_ARGS__; return 1; } } while (false)

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    qint64 now = 0;
    constexpr qint64 minute = 60000;
    SleepTimer timer;
    timer.clock = [&now] { return now; };
    QStringList notices;
    int expiries = 0;
    QObject::connect(&timer, &SleepTimer::announced, [&](const QString &text) { notices << text; });
    QObject::connect(&timer, &SleepTimer::expired, [&] { ++expiries; });
    const auto at = [&](qint64 time) { now = time; timer.update(); };

    CHECK(timer.options().size() == 10 && timer.options().first() == "Off" && timer.options().last() == "At end of folder");
    CHECK(!timer.active() && timer.label(2) == "30 min");

    // Minutes count from when they are chosen.
    timer.setPlaying(true);
    timer.choose(SleepTimer::Minutes30);
    CHECK(timer.remaining() == "30 min left" && notices.last() == "Sleep timer · 30 min");
    at(18 * minute);
    CHECK(timer.remaining() == "12 min left" && timer.label(SleepTimer::Minutes30) == "30 min · 12 min left", << timer.label(2));
    CHECK(timer.label(SleepTimer::Minutes15) == "15 min");
    CHECK(!timer.warning());
    at(29 * minute);
    CHECK(timer.warning() && timer.warningText() == "Stopping in 1 min" && timer.extendText() == "+15 min" && timer.canExtend());
    CHECK(timer.countdown() == "1:00", << timer.countdown());
    timer.setPlaying(false);
    CHECK(!timer.warning(), << "no warning while paused");
    timer.setPlaying(true);
    at(29 * minute + 30000);
    CHECK(timer.remaining() == "< 1 min left" && timer.countdown() == "0:30");
    CHECK(expiries == 0);
    at(30 * minute);
    CHECK(expiries == 1 && timer.active() && timer.expiring() && !timer.warning() && !timer.canExtend());
    at(31 * minute);
    CHECK(expiries == 1, << "the timer fires once");
    timer.end();
    CHECK(!timer.active() && notices.last() == "Sleep timer ended");

    // +15 min a minute before the end.
    now = 0;
    timer.choose(SleepTimer::Minutes15);
    at(14 * minute);
    CHECK(timer.warning());
    timer.extend();
    CHECK(timer.remaining() == "16 min left" && !timer.warning() && notices.last() == "Sleep timer · 16 min left", << timer.remaining());
    timer.cancel();
    CHECK(!timer.active() && timer.choice() == SleepTimer::Off && notices.last() == "Sleep timer off");
    timer.cancel();
    CHECK(notices.last() == "Sleep timer off" && notices.count("Sleep timer off") == 1, << "an idle timer has nothing to cancel");

    // Another choice replaces the running one.
    now = 0;
    timer.choose(SleepTimer::Minutes30);
    at(10 * minute);
    timer.choose(SleepTimer::Minutes45);
    CHECK(timer.remaining() == "45 min left" && timer.choice() == SleepTimer::Minutes45);
    timer.choose(SleepTimer::Off);
    CHECK(!timer.active() && notices.last() == "Sleep timer off");

    // Files count only when they play to their end.
    timer.setFollowing(5);
    timer.choose(SleepTimer::Episodes2);
    CHECK(timer.remaining() == "2 left" && timer.label(SleepTimer::Episodes2) == "After 2 episodes · 2 left");
    CHECK(!timer.stopsAfterThisFile() && timer.overridesCompletion());
    timer.fileChanged();
    timer.setFollowing(4);
    CHECK(timer.remaining() == "2 left", << "a file opened by hand counts nothing");
    CHECK(!timer.finishFile() && timer.remaining() == "1 left");
    CHECK(!timer.stopsAfterThisFile() && timer.overridesCompletion(), << "the finished file still loads the next one");
    timer.fileChanged();
    timer.setFollowing(3);
    CHECK(timer.stopsAfterThisFile() && !timer.overridesCompletion());
    timer.setTimeLeft(2 * minute);
    CHECK(!timer.warning());
    timer.setTimeLeft(minute - 4500);
    CHECK(timer.countdown() == "0:56", << timer.countdown());
    CHECK(timer.warning() && timer.warningText() == "Stopping after this episode" && timer.extendText() == "+1 episode" && timer.canExtend());
    // One more episode lets this one finish into the next.
    timer.extend();
    CHECK(timer.remaining() == "2 left" && !timer.stopsAfterThisFile() && !timer.warning() && timer.choice() == SleepTimer::Episodes2);
    CHECK(notices.last() == "Sleep timer · 2 left");
    CHECK(!timer.finishFile());
    timer.fileChanged();
    timer.setFollowing(2);
    CHECK(timer.stopsAfterThisFile() && timer.finishFile());
    timer.end();

    // With nothing to follow, this file is the last, and one more is not offered.
    timer.fileChanged();
    timer.choose(SleepTimer::Episodes3);
    CHECK(!timer.stopsAfterThisFile(), << "unknown until the folder is read");
    timer.setFollowing(0);
    timer.setTimeLeft(1000);
    CHECK(timer.stopsAfterThisFile() && timer.warning() && !timer.canExtend());
    timer.extend();
    CHECK(timer.remaining() == "3 left" && timer.stopsAfterThisFile());

    // The end of the folder counts the files still to play, this one included.
    timer.fileChanged();
    timer.choose(SleepTimer::Folder);
    CHECK(timer.label(SleepTimer::Folder) == "At end of folder");
    timer.setFollowing(3);
    CHECK(timer.label(SleepTimer::Folder) == "At end of folder · 4 left" && !timer.stopsAfterThisFile());
    timer.setFollowing(0);
    CHECK(timer.stopsAfterThisFile() && !timer.canExtend());
    timer.clear();
    CHECK(!timer.active() && notices.last() == "Sleep timer · At end of folder", << "clearing shows nothing");

    // A shortened minute drives the whole timer.
    timer.setMinute(100);
    now = 0;
    timer.choose(SleepTimer::Minutes15);
    at(1499);
    CHECK(expiries == 1);
    at(1500);
    CHECK(expiries == 2);
    timer.clear();
    qInfo("Sleep timer checks passed");
    return 0;
}
