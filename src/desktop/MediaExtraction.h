#pragma once
#include "MediaProcess.h"
#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QFileInfo>
#include <QMutex>
#include <QThread>
#include <QTimer>
#include <QVariant>
#include <QtEndian>
#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>

namespace MediaExtraction {
inline QVariantMap selectedTrack(const QVariantList &tracks) {
    for (const auto &item : tracks)
        if (item.toMap()["selected"].toBool()) return item.toMap();
    return {};
}

inline QStringList input(const QString &media, const QVariantMap &track, bool audio) {
    const auto external = track["external"].toString();
    const auto source = external.isEmpty() ? media : external;
    const int stream = track.value("stream", -1).toInt();
    if (!QFileInfo(source).isFile() || (external.isEmpty() && stream < 0)) return {};
    return {"-i", source, "-map", external.isEmpty() ? QString("0:%1").arg(stream) : audio ? "0:a:0" : "0:s:0"};
}

// How far ahead of its picture sound can be stored. FFmpeg writes a file without waiting longer
// than 10 s for a picture, and around 90 of them can be on their way through a slow encoder. So
// it's nothing in a film, but a minute or more in a talk with one picture a second.
inline double furthestAhead(double frameRate) { return frameRate > 0 ? std::clamp(100 / frameRate, 10., 300.) : 10; }

// Where playback starts counting, in the timestamps of the file with the selected track.
// An external file counts from its own start, which mpv doesn't report.
inline std::optional<double> origin(const QVariantMap &track, double mediaStart) {
    return track["external"].toString().isEmpty() ? std::optional(mediaStart) : std::nullopt;
}

// FFmpeg arguments that write one track as raw mono samples on the playback clock. Raw
// samples carry no times, so a late start or a gap becomes silence, and each sample's place
// gives its time: sample n plays at from + n / rate. Append the output file or pipe:1.
//
// FFmpeg rebuilds its filters when a recording changes channel layout or sample rate, and
// first_pts=0 would then add silence from the beginning again. So the first output only
// converts the sound to one format, and a loopback decoder (FFmpeg 7) returns it to a
// second filter that is never rebuilt. That decoder fails without any sound, so a stretch
// without any gets 5 ms of silence. The first output runs a little longer than asked, as
// resampling needs the sound after a section to end it properly.
//
// FFmpeg counts TS and MPG files from the start of the mapped track, but mpv from the
// earliest one, so times come from the container's own timestamps, less mpv's origin.
//
// FFmpeg seeks by the picture. A file can store sound well before the picture it belongs to,
// and a section then starts with silence instead. Reading from further back finds that sound.
inline QStringList timedAudio(const QStringList &input, std::optional<double> origin, int rate,
                              double from = 0, double length = 0, const QString &filters = {}, int channels = 1, double back = 0) {
    const auto shift = QString::number(origin.value_or(0) + from, 'f', 6);
    QStringList args{"-copyts"};
    if (!origin) args << "-start_at_zero";
    if (from > back) {
        if (origin) args << "-seek_timestamp" << "1";
        args << "-ss" << QString::number(origin.value_or(0) + from - back, 'f', 6) << "-noaccurate_seek";
    }
    const auto limit = length > 0 ? QStringList{"-t", QString::number(length, 'f', 3)} : QStringList();
    return args + input + QStringList{"-vn", "-sn", "-dn", "-af",
            QString("asetpts=PTS-(%1)/TB,atrim=start=0").arg(shift) + (length > 0 ? ":end=" + QString::number(length + .1, 'f', 3) : QString()) +
            (filters.isEmpty() ? QString() : "," + filters) + ",apad=whole_dur=0.005",
            "-ac", QString::number(channels), "-ar", QString::number(rate), "-c:a", "pcm_s16le", "-f", "null", "-",
        "-dec", "0:0", "-filter_complex", "[dec:0]aresample=async=1:first_pts=0[timed]", "-map", "[timed]"} + limit +
        QStringList{"-f", "s16le"};
}

// Averaging two channels to mono silences sound that is inverted in one of them, although it
// can be heard. These filters for timedAudio keep it. They mix the track to two channels, or
// one if it's mono, at the levels -ac 1 uses. Half their sum is then the usual mono sample,
// and half their difference is what mono leaves out.
inline QString mixed(int rate) {
    return QString("aresample=%1,aformat=sample_fmts=s16:channel_layouts=mono|stereo,").arg(rate);
}
// The larger of the two at each sample, which has no sign, so only for peaks. It's never quite
// zero, which leaves zero for the silence timedAudio adds where FFmpeg found no sound.
inline QString loudest(int rate) {
    return mixed(rate) + "aeval=max(1/32768\\,(abs(val(0))+abs(val(nb_in_channels-1)))/2):c=mono";
}
// Both, as two channels.
inline QString sumAndDifference(int rate) {
    return mixed(rate) + "aeval=(val(0)+val(nb_in_channels-1))/2|(val(0)-val(nb_in_channels-1))/2:c=stereo";
}
// Only what mono leaves out.
inline QString difference(int rate) {
    return mixed(rate) + "aeval=(val(0)-val(nb_in_channels-1))/2:c=mono";
}

// The level of the loudest few seconds of mono PCM, from 0 to 1. Stops reading at a level that is enough.
inline double level(QIODevice &pcm, double enough = 1) {
    double loudest = 0;
    while (loudest < enough) {
        const auto part = pcm.read(65536);
        if (part.size() < 2) break;
        double power = 0;
        for (qsizetype i = 0; i + 2 <= part.size(); i += 2) {
            const double sample = qFromLittleEndian<qint16>(part.constData() + i) / 32768.;
            power += sample * sample;
        }
        loudest = std::max(loudest, std::sqrt(power / (part.size() / 2)));
    }
    return loudest;
}
// Whether mono PCM is so quiet that its difference is worth decoding too.
inline bool faint(double mono) { return mono < .03; }
inline bool faint(QIODevice &mono) { return faint(level(mono, .03)); }
// Lossy codecs leave a trace of inverted sound in mono, more than 20 dB below the difference.
inline double cancelling(double mono) { return std::max(.001, 10 * mono); }
inline bool cancelled(QIODevice &mono, QIODevice &difference) {
    const double enough = cancelling(level(mono));
    return level(difference, enough) >= enough;
}

// Programs that stop() has killed and that haven't ended yet. A drive that no longer answers can keep one for as
// long as it likes, so nothing waits for them. They have no parent, because quitting would wait for it to be deleted.
struct Ending {
    MediaProcess *process = nullptr;
    // The file it reads.
    QString source;
    // What the program may still use, such as its temporary folder. It goes once the program has ended. If Player
    // quits first, the next start removes a JobFolder.
    std::shared_ptr<void> files;
};
// Never destroyed, because that would delete the files while their program still runs.
inline auto &ending = *new QList<Ending>;
// Threads that wait for their own programs use the list too.
inline auto &endingLock = *new QMutex;
// Opening one file after another would otherwise leave ever more programs behind, and so would looking at pictures of
// one. The limit for each file is low, so that one that can't be read doesn't hold up the others.
constexpr int mostEnding = 16, mostEndingPerFile = 2;
constexpr auto sourceProperty = "source";

// Works in every thread. Outside the interface thread, call it only when no signal of the process is being handled.
template<typename Process>
void stop(Process *&slot, std::shared_ptr<void> files = {}) {
    MediaProcess *process = std::exchange(slot, nullptr);
    if (!process) return;
    process->disconnect();
    // Timers that watch the process, such as stream()'s idle limit, could otherwise still
    // report back while a killed process takes its time to end, as on a drive that no
    // longer answers.
    for (auto *timer : process->findChildren<QTimer *>(Qt::FindDirectChildrenOnly)) {
        timer->stop();
        timer->disconnect();
    }
    // The interface thread sees to the rest, as the current one may end before the program.
    auto *main = QCoreApplication::instance()->thread();
    if (process->state() == QProcess::NotRunning) {
        if (process->thread() != main) process->moveToThread(main);
        process->deleteLater();
        return;
    }
    process->setParent(nullptr);
    const auto ended = [process] {
        // Its files are deleted after the lock is released, because that can take long.
        Ending old;
        const QMutexLocker lock(&endingLock);
        const auto at = std::find_if(ending.cbegin(), ending.cend(), [process](const Ending &one) { return one.process == process; });
        if (at != ending.cend()) old = ending.takeAt(at - ending.cbegin());
        process->deleteLater();
    };
    QObject::connect(process, &MediaProcess::finished, process, ended);
    QObject::connect(process, &MediaProcess::errorOccurred, process, [ended](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) ended();
    });
    {
        const QMutexLocker lock(&endingLock);
        ending.append({process, process->property(sourceProperty).toString(), std::move(files)});
    }
    process->kill();
    if (process->thread() != main) process->moveToThread(main);
}

// For quitting. Most programs end within moments of being killed, and their files can still go then.
inline void removeFiles(int msecs) {
    const QDeadlineTimer limit(msecs);
    QList<MediaProcess *> programs;
    {
        const QMutexLocker lock(&endingLock);
        for (const auto &old : std::as_const(ending))
            if (old.files) programs.append(old.process);
    }
    for (auto *process : programs) process->waitForFinished(int(limit.remainingTime()));
}

inline bool hasRoom(const QString &source) {
    const QMutexLocker lock(&endingLock);
    return ending.size() < mostEnding &&
        std::count_if(ending.cbegin(), ending.cend(), [&](const Ending &old) { return old.source == source; }) < mostEndingPerFile;
}

// The file that FFmpeg or ffprobe reads with these arguments.
inline QString source(const QStringList &arguments) {
    const auto input = arguments.indexOf("-i");
    return input < 0 ? arguments.value(arguments.size() - 1) : arguments.value(input + 1);
}

// Launches a program that reads the source, at once or as soon as there's room.
template<typename Launch>
void whenRoom(MediaProcess *process, const QString &source, Launch launch) {
    process->setProperty(sourceProperty, source);
    // Its owner stops it too, but a drive that doesn't answer can keep Player from getting that far.
    QObject::connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, process, [process] { process->kill(); });
    if (hasRoom(source)) {
        launch();
        return;
    }
    auto *room = new QTimer(process);
    QObject::connect(room, &QTimer::timeout, process, [room, source, launch] {
        if (!hasRoom(source)) return;
        room->stop();
        launch();
    });
    room->start(100);
}

inline void start(MediaProcess *process, const QString &program, const QStringList &arguments) {
    whenRoom(process, source(arguments), [process, program, arguments] { process->start(program, arguments); });
}

// The same for a thread that waits for its program. Returns whether it started one before it had to stop.
template<typename Stopped>
bool startAndBlock(MediaProcess *process, const QString &program, const QStringList &arguments, Stopped stopped) {
    const auto file = source(arguments);
    process->setProperty(sourceProperty, file);
    while (!hasRoom(file)) {
        if (stopped()) return false;
        QThread::msleep(50);
    }
    process->start(program, arguments);
    return true;
}

// One bounded, cancellable child for each source. Disconnected completions cannot
// publish old results after a file/track change.
template<typename Done>
void run(QObject *owner, MediaProcess *&slot, const QString &program, const QStringList &args, Done done, int timeoutMs = 45000) {
    stop(slot);
    auto *task = slot = new MediaProcess(owner);
    auto *limit = new QTimer(task);
    limit->setSingleShot(true);
    auto finish = [task, &slot, done](bool ok) {
        const auto output = ok ? task->readAllStandardOutput() : QByteArray();
        stop(slot);
        done(output);
    };
    task->setStandardErrorFile(MediaProcess::nullDevice());
    QObject::connect(task, &MediaProcess::errorOccurred, owner, [finish](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) finish(false);
    });
    QObject::connect(task, &MediaProcess::finished, owner, [finish](int code, QProcess::ExitStatus status) {
        finish(code == 0 && status == QProcess::NormalExit);
    });
    QObject::connect(task, &MediaProcess::readyReadStandardOutput, task, [task] {
        if (task->bytesAvailable() > 24 * 1024 * 1024) task->kill();
    });
    QObject::connect(limit, &QTimer::timeout, owner, [finish] { finish(false); });
    limit->start(timeoutMs);
    start(task, program, args);
}

template<typename Done>
void extract(QObject *owner, MediaProcess *&slot, const QStringList &args, Done done, int timeoutMs = 45000) {
    run(owner, slot, "ffmpeg", QStringList{"-nostdin", "-v", "error", "-threads", "1", "-protocol_whitelist", "file,pipe"} + args,
        done, timeoutMs);
}

enum class Outcome { Finished, Failed, TimedOut };

// Hands over the output as it arrives. A slow source can take as long as it needs, but
// the child is stopped once nothing has arrived for the given time.
template<typename Data, typename Done>
void stream(QObject *owner, MediaProcess *&slot, const QStringList &args, Data data, Done done, int idleMs) {
    stop(slot);
    auto *task = slot = new MediaProcess(owner);
    auto *idle = new QTimer(task);
    idle->setSingleShot(true);
    auto finish = [task, idle, &slot, data, done](Outcome outcome) {
        idle->stop();
        const auto rest = task->readAllStandardOutput();
        if (!rest.isEmpty()) data(rest);
        stop(slot);
        done(outcome);
    };
    task->setStandardErrorFile(MediaProcess::nullDevice());
    QObject::connect(task, &MediaProcess::errorOccurred, owner, [finish](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) finish(Outcome::Failed);
    });
    QObject::connect(task, &MediaProcess::finished, owner, [finish](int code, QProcess::ExitStatus status) {
        finish(code == 0 && status == QProcess::NormalExit ? Outcome::Finished : Outcome::Failed);
    });
    QObject::connect(task, &MediaProcess::readyReadStandardOutput, owner, [task, idle, data] {
        idle->start();
        data(task->readAllStandardOutput());
    });
    QObject::connect(idle, &QTimer::timeout, owner, [finish] { finish(Outcome::TimedOut); });
    idle->start(idleMs);
    start(task, "ffmpeg", QStringList{"-nostdin", "-v", "error", "-threads", "1", "-protocol_whitelist", "file,pipe"} + args);
}
}
