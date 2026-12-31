#pragma once
#include "DriveQuestion.h"
#include "MediaProcess.h"

#include <QDeadlineTimer>
#include <QHash>
#include <QMap>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <functional>
#include <optional>

// Evens out the loudness of videos. Each file's audio streams are measured once with
// FFmpeg's EBU R128 scanner, and a fixed gain brings the selected one to a common level.
namespace LoudnessScan {
// Raise a measurement made with an older method, so the file is measured again.
constexpr int method = 1;
// The EBU R128 broadcast level, and the scanner's absolute gate: anything at or below it has no level.
constexpr double reference = -23, silence = -70;
// A near-silent track would otherwise sit in constant limiting.
constexpr double boostCap = 10, cutFloor = -20;

// ffprobe arguments that list a file's streams, with their type and whether a video stream is cover art.
QStringList probeArguments(const QString &path);
// The audio streams to measure. None unless the file has a real video stream.
QList<int> parseStreams(const QByteArray &output);
// ffmpeg arguments that measure every listed stream in one read of the file.
QStringList measureArguments(const QString &path, const QList<int> &streams);
// The integrated loudness of each stream, from ffmpeg's log. Empty unless every stream reported one.
QMap<int, double> parseLevels(const QByteArray &log, const QList<int> &streams);
// The gain in dB, rounded to a tenth, that brings a level to the reference.
double gain(double lufs);

// Kept per file in the settings, keyed by the identity playback records use, so a
// renamed file keeps its levels. A new size, modification time or method is stale.
struct Snapshot {
    QString identity;
    qint64 size = -1, modified = -1;
    bool operator==(const Snapshot &other) const {
        return identity == other.identity && size == other.size && modified == other.modified;
    }
    bool operator!=(const Snapshot &other) const { return !(*this == other); }
};
std::optional<Snapshot> snapshot(const QString &path);
// The levels kept for a file. With its snapshot, this doesn't ask the drive.
std::optional<QMap<int, double>> stored(const Snapshot &file);
std::optional<QMap<int, double>> stored(const QString &path);
void store(const Snapshot &file, const QMap<int, double> &levels);
}

class Loudness final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled NOTIFY changed)
    // For checks: the gain the playing video should have, what it has now, the file being
    // measured and how many measurements have started.
    Q_PROPERTY(double target MEMBER target NOTIFY changed)
    Q_PROPERTY(double applied MEMBER applied NOTIFY changed)
    Q_PROPERTY(QString measuring READ measuring NOTIFY changed)
    Q_PROPERTY(int runs MEMBER runs NOTIFY changed)
public:
    // Applies a gain to the playing file. False when it has to wait, and the same step is tried
    // again on the next tick; rewrite asks for the last one to be written if mpv refuses it.
    using Apply = std::function<bool(double dB, bool rewrite)>;
    // How long measuring waits after a file opened and after a failed run, and how long one run may take, in
    // milliseconds. Tests shorten them.
    static inline int settlePause = 2000, retryPause = 30 * 1000, timeLimit = 15 * 60 * 1000;
    // How often a failed file is tried again while the same video stays open.
    static constexpr int retries = 2;
    explicit Loudness(Apply apply);
    ~Loudness() override;
    bool enabled() const { return on; }
    void setEnabled(bool value);
    // A file finished loading. Its snapshot was taken before that, because this doesn't ask the drive. Returns its
    // starting gain, which the caller sets before the audio starts.
    double opened(const QString &path, bool video, int stream, const std::optional<LoudnessScan::Snapshot> &file);
    // Playback began, so measuring can start soon without slowing the opening.
    void started();
    // The selected audio stream changed. Its gain applies at once, since the switch interrupts the sound.
    double streamChanged(int stream);
    // What Player would open next, measured after the playing file.
    void setNext(const QString &path);
    // Another file is about to open. Its own measurement keeps running; any other stops.
    void leaving(const QString &opening);
    // Player returned to History, so nothing needs measuring.
    void closed();
    QString measuring() const { return running; }
signals:
    void changed();
private:
    void refresh();
    void launch(const QString &path, const std::optional<LoudnessScan::Snapshot> &file);
    void run(const QString &program, const QStringList &arguments);
    void finished();
    // Ends a run that failed. The file has another turn after a pause, unless it had enough of them.
    void fail();
    // Ends a run that isn't worth repeating.
    void giveUp();
    void ended();
    void cancel();
    double storedGain() const;
    void rampTo(double value);
    void step();
    Apply apply;
    MediaProcess *process = nullptr;
    QTimer settle, ramp, deadline, retry;
    QString current, next, running;
    QList<int> streams;
    // The current file as it was when it opened, or when it was measured since.
    std::optional<LoudnessScan::Snapshot> playingFile;
    // What to measure next, or whether the measured file is still the same.
    DriveQuestion looking;
    std::optional<LoudnessScan::Snapshot> scanned;
    // Files measured or given up while the current one played, so one that keeps changing, or
    // can't be measured, isn't read again and again. The next file to open starts afresh.
    QSet<QString> done;
    // Files whose runs failed, and how long their next one still waits.
    struct Failure { int runs = 0; QDeadlineTimer pause; };
    QHash<QString, Failure> failures;
    int stream = -1, steps = 0, runs = 0;
    double target = 0, applied = 0, from = 0;
    bool on = false, video = false, playing = false, probing = false;
};
