#include "Segments.h"
#include "Playback.h"
#include <QDir>
#include <QLocale>
#include <QSettings>
#include <QStandardPaths>

Segments::Segments(Playback &p, bool headless) : player(p) {
    queue.setMaxThreadCount(1);
    queue.setThreadPriority(QThread::LowPriority);
    if (!headless) {
        auto root = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
        if (!root.isEmpty()) {
            cache = root + "/signatures-v3";
            older = root + "/signatures-v2";
            // The first version ignored gaps in the audio, so its times can be wrong.
            queue.start([old = root + "/signatures-v1"] {
                EpisodeAudio::trim(old, 0);
                QDir().rmdir(old);
            });
        }
    }
    QSettings settings;
    autoIntro = settings.value("segments/intro", false).toBool();
    autoOutro = settings.value("segments/outro", false).toBool();
    limit = qBound(0, settings.value("segments/limit", 100).toInt(), 1000);
    connect(this, &Segments::optionsChanged, this, [this] {
        QSettings().setValue("segments/intro", autoIntro);
        QSettings().setValue("segments/outro", autoOutro);
    });
    connect(this, &Segments::limitChanged, this, [this] {
        QSettings().setValue("segments/limit", limit);
        ++generation;
        maintain(false);
        key.clear();
        detect();
    });
    connect(&p, &Playback::mediaChanging, this, [this] {
        ++generation;
        result = {};
        key.clear();
        dismissalKey.clear();
        dismissed = skipped = current = 0;
        emit rangesChanged();
        emit activeChanged();
    });
    connect(&p, &Playback::mediaReady, this, &Segments::detect, Qt::QueuedConnection);
    connect(&p, &Playback::folderChanged, this, &Segments::detect, Qt::QueuedConnection);
    connect(&p, &Playback::tracksChanged, this, &Segments::detect, Qt::QueuedConnection);
    connect(&p, &Playback::changed, this, &Segments::update);
    if (!cache.isEmpty() && limit) queue.start([older = older, cache = cache] { EpisodeAudio::convert(older, cache); });
    maintain(false);
}

Segments::~Segments() {
    ++generation;
    queue.waitForDone();
}

void Segments::reset() {
    autoIntro = autoOutro = false;
    emit optionsChanged();
    limit = 100;
    emit limitChanged();
}

QString Segments::used() const { return QLocale().formattedDataSize(bytes); }

void Segments::maintain(bool clearAll) {
    if (cache.isEmpty()) return;
    queue.start([this, maximum = clearAll ? 0 : limit * 1000000LL] {
        const auto count = EpisodeAudio::trim(cache, maximum, older);
        QMetaObject::invokeMethod(this, [this, count] {
            bytes = count;
            emit usedChanged();
        });
    });
}

void Segments::clear() {
    ++generation;
    maintain(true);
}

void Segments::assume(const QString &path, const EpisodeAudio::Result &known) {
    assumed[path] = known;
    key.clear();
    detect();
}

void Segments::detect() {
    if (!player.loaded || !player.hasVideo || player.duration <= 0) return;
    EpisodeAudio::Track audio;
    audio.count = 0;
    bool found = false;
    for (const auto &item : std::as_const(player.audioTracks)) {
        const auto track = item.toMap();
        if (!track["external"].toString().isEmpty()) continue;
        if (track["selected"].toBool()) {
            audio.stream = track.value("stream",-1).toInt();
            audio.language = track["lang"].toString();
            audio.ordinal = audio.count;
            found = audio.stream >= 0;
        }
        ++audio.count;
    }
    const auto path = player.mediaPath();
    const auto next = QString::number(audio.stream) + "|" + player.episodes.join('\n');
    if (next == key) return;
    key = next;
    unsigned request = ++generation;
    dismissalKey = EpisodeAudio::dismissalKey(path);
    dismissed = QSettings().value(dismissalKey, 0).toInt();
    result = assumed.value(path);
    emit rangesChanged();
    update();
    const int kinds = ((result.opening.second ? 0 : 1) | (result.ending.second ? 0 : 2)) & ~dismissed;
    if (!found || player.duration < 100 || !kinds || ((!limit || cache.isEmpty()) && player.episodes.size()<2)) return;
    queue.start([this, request, path, audio, given = result, duration = player.duration, start = player.startTime(),
                 files = player.episodes, budget = limit] {
        if (request != generation) return;
        const auto publish = [this, request, given](EpisodeAudio::Result matches) {
            if (given.opening.second) {
                matches.opening = given.opening;
                matches.offerStart = given.offerStart;
            }
            if (given.ending.second) matches.ending = given.ending;
            QMetaObject::invokeMethod(this, [this, matches, request] {
                if (request != generation) return;
                result = matches;
                emit rangesChanged();
                update();
            });
        };
        publish(EpisodeAudio::analyze(path, audio, duration, files, budget ? cache : QString(), generation, request, start, publish));
        const auto count = EpisodeAudio::trim(cache, budget * 1000000LL, older);
        QMetaObject::invokeMethod(this, [this, request, count] {
            if (request != generation) return;
            bytes = count;
            emit usedChanged();
        });
    });
}

EpisodeAudio::Span Segments::range(int kind) const {
    if (kind == 0 || (dismissed & kind)) return {};
    auto span = kind == 1 ? result.opening : result.ending;
    if (!span.second) return {};
    return {qMax(0., span.first + delay), qMin(player.duration, span.second + delay)};
}

QVariantList Segments::ranges() const {
    QVariantList list;
    for (int kind : {1,2}) {
        auto span = range(kind);
        if (span.second > span.first)
            list << QVariantMap{{"start",span.first},{"end",span.second},{"name",kind == 1 ? tr("Intro") : tr("Outro")}};
    }
    return list;
}

void Segments::update() {
    if (delay != player.audioDelay) { delay = player.audioDelay; emit rangesChanged(); }
    int kind = 0;
    for (int id : {1,2}) {
        auto span = range(id);
        if (id == 1 && span.second && result.offerStart >= 0)
            span.first = qMax(0.,result.offerStart + delay);
        if (player.position >= span.first && player.position < span.second) kind = id;
    }
    if (current != kind) { current = kind; emit activeChanged(); }
    if (kind && !(skipped & kind) && (kind == 1 ? autoIntro : autoOutro) &&
        !player.paused && !player.clipEditing && !player.abLoop.active() && !player.seekInProgress()) skip();
}

void Segments::skip() {
    if (!current) return;
    const int kind = current;
    skipped |= kind;
    player.seek(range(kind).second);
    player.save();
    emit player.indicatorRequested("next", kind == 1 ? tr("Intro skipped") : tr("Outro skipped"), -1);
}

void Segments::toggle(int kind) {
    if (dismissalKey.isEmpty() || (kind != 1 && kind != 2)) return;
    dismissed ^= kind;
    QSettings().setValue(dismissalKey, dismissed);
    key.clear();
    detect();
}
