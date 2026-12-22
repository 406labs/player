#pragma once
#include <QElapsedTimer>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <functional>

// When playback stops for the night: after some minutes, after some files that play to
// their end, or at the end of the folder. It knows nothing about mpv. Playback reports
// what happens to the open file and carries out the fade and the pause.
class SleepTimer final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QStringList options READ options CONSTANT)
    Q_PROPERTY(int choice READ choice NOTIFY changed)
    Q_PROPERTY(bool active READ active NOTIFY changed)
    Q_PROPERTY(bool countsFiles READ countsFiles NOTIFY changed)
    Q_PROPERTY(QString remaining READ remaining NOTIFY changed)
    Q_PROPERTY(bool warning READ warning NOTIFY changed)
    Q_PROPERTY(QString warningText READ warningText NOTIFY changed)
    // Minutes and seconds until playback stops, while the warning shows.
    Q_PROPERTY(QString countdown READ countdown NOTIFY changed)
    Q_PROPERTY(bool canExtend READ canExtend NOTIFY changed)
    Q_PROPERTY(QString extendText READ extendText NOTIFY changed)
public:
    enum Choice { Off, Minutes15, Minutes30, Minutes45, Minutes60, Minutes90, Episodes1, Episodes2, Episodes3, Folder };
    explicit SleepTimer(QObject *parent = nullptr);
    // Milliseconds on a clock that never goes back. Tests replace it.
    std::function<qint64()> clock;
    // The length of a minute in milliseconds. Shorter in tests.
    void setMinute(int milliseconds);
    int minute() const { return minuteLength; }

    QStringList options() const;
    int choice() const { return chosen; }
    bool active() const { return chosen != Off; }
    bool countsMinutes() const { return chosen >= Minutes15 && chosen <= Minutes90; }
    bool countsFiles() const { return chosen >= Episodes1; }
    // "12 min left", "2 left", or empty when nothing is known yet.
    QString remaining() const;
    bool warning() const { return warned; }
    QString warningText() const;
    QString countdown() const;
    bool canExtend() const;
    QString extendText() const;
    // An option's text, with what is left when it is the one chosen.
    Q_INVOKABLE QString label(int index) const;
    Q_INVOKABLE void choose(int index);
    // Fifteen more minutes, or one more file.
    Q_INVOKABLE void extend();
    // Off, with a notice.
    Q_INVOKABLE void cancel();
    // Off, without a notice.
    void clear();
    // The timer has done its job.
    void end();

    // What Playback reports about the open file.
    void setPlaying(bool value);
    // Files that would play on after this one, or -1 while that is unknown.
    void setFollowing(int files);
    // Real milliseconds left in this file at the current speed, or -1.
    void setTimeLeft(double milliseconds);
    void fileChanged();
    // The open file played to its end. True when the timer stops here.
    bool finishFile();
    // Whether the open file is the last one the timer lets play.
    bool stopsAfterThisFile() const;
    // While a file timer counts, every finished file loads the next one.
    bool overridesCompletion() const { return countsFiles() && (advancing || !stopsAfterThisFile()); }
    // A minute timer whose time is up and that Playback is now stopping.
    bool expiring() const { return fired; }
    void update();
signals:
    void changed();
    // A minute timer's time is up.
    void expired();
    void announced(const QString &text);
private:
    qint64 left() const;
    void start(int index);
    void refresh();
    QElapsedTimer monotonic;
    QTimer tick;
    int minuteLength = 60000;
    int chosen = Off;
    qint64 deadline = 0;
    int files = 0, following = -1;
    double timeLeft = -1;
    bool playing = false, advancing = false, fired = false, warned = false;
    // What the properties showed last, so an unchanged second notifies nothing.
    QString shown;
};
