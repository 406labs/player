#include "Segments.h"
#include "Playback.h"
#include <QDir>
#include <QLocale>
#include <QSettings>
#include <QStandardPaths>
#include <algorithm>

using EpisodeAudio::Kind;
using EpisodeAudio::Segment;
using EpisodeAudio::Span;

// The first two are in saved settings.
static int number(Kind kind) { return kind == Kind::Intro ? 1 : kind == Kind::Outro ? 2 : 4; }
// Its edges can move a little when another episode is compared, so the middle stands for a segment.
static double middle(const Segment &segment) { return (segment.span.first + segment.span.second) / 2; }
static bool holds(const Segment &segment, const QVariantList &times) {
    return std::any_of(times.cbegin(), times.cend(), [&](const QVariant &time) {
        return time.toDouble() >= segment.span.first && time.toDouble() < segment.span.second;
    });
}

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
    autoBreak = settings.value("segments/break", false).toBool();
    autoOutro = settings.value("segments/outro", false).toBool();
    limit = qBound(0, settings.value("segments/limit", 100).toInt(), 1000);
    connect(this, &Segments::optionsChanged, this, [this] {
        QSettings().setValue("segments/intro", autoIntro);
        QSettings().setValue("segments/break", autoBreak);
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
        found.clear();
        playing = {};
        breaks.clear();
        skipped.clear();
        key.clear();
        dismissalKey.clear();
        hidden = current = 0;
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
    autoIntro = autoBreak = autoOutro = false;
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

void Segments::assume(const QString &path, const QList<Segment> &known) {
    assumed[path] = known;
    key.clear();
    detect();
}

void Segments::detect() {
    if (!player.loaded || !player.hasVideo || player.duration <= 0) return;
    EpisodeAudio::Track audio;
    audio.count = 0;
    bool selected = false;
    for (const auto &item : std::as_const(player.audioTracks)) {
        const auto track = item.toMap();
        if (!track["external"].toString().isEmpty()) continue;
        if (track["selected"].toBool()) {
            audio.stream = track.value("stream",-1).toInt();
            audio.language = track["lang"].toString();
            audio.ordinal = audio.count;
            selected = audio.stream >= 0;
        }
        ++audio.count;
    }
    const auto path = player.mediaPath();
    const auto next = QString::number(audio.stream) + "|" + player.episodes.join('\n');
    if (next == key) return;
    key = next;
    unsigned request = ++generation;
    dismissalKey = EpisodeAudio::dismissalKey(path);
    const QSettings settings;
    hidden = settings.value(dismissalKey, 0).toInt();
    breaks = settings.value(dismissalKey + "-breaks").toList();
    found = assumed.value(path);
    emit rangesChanged();
    update();
    if (!selected || player.duration < 100 || assumed.contains(path) || ((!limit || cache.isEmpty()) && player.episodes.size()<2)) return;
    queue.start([this, request, path, audio, duration = player.duration, start = player.startTime(),
                 files = player.episodes, budget = limit] {
        if (request != generation) return;
        const auto publish = [this, request](const QList<Segment> &segments) {
            QMetaObject::invokeMethod(this, [this, segments, request] {
                if (request != generation) return;
                found = segments;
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

bool Segments::visible(const Segment &segment) const {
    return segment.kind == Kind::Break ? !holds(segment, breaks) : !(hidden & number(segment.kind));
}

Span Segments::range(const Segment &segment) const {
    return {qMax(0., segment.span.first + (segment.startCut ? 0 : delay)), qMin(player.duration, segment.span.second + (segment.endCut ? 0 : delay))};
}

bool Segments::plays(const Segment &segment) const {
    const double frame = player.frameRate() > 0 ? 1/player.frameRate() : 0;
    // The frame before a cut is the last one of the scene. Skipping any later shows a moment of the segment.
    const double start = segment.startCut ? segment.span.first - 1.5*frame : segment.offerStart + delay;
    // A skip lands on the first frame after the cut, which can be a rounding error before it.
    const double end = range(segment).second - (segment.endCut ? .5*frame : 0);
    return player.position >= qMax(0., start) && player.position < end;
}

QVariantList Segments::ranges() const {
    QVariantList list;
    for (const auto &segment : found) {
        const auto span = range(segment);
        if (visible(segment) && span.second > span.first)
            list << QVariantMap{{"start",span.first},{"end",span.second},
                                {"name",segment.kind == Kind::Intro ? tr("Intro") : segment.kind == Kind::Break ? tr("Break") : tr("Outro")}};
    }
    return list;
}

bool Segments::hasBreaks() const {
    return std::any_of(found.cbegin(), found.cend(), [](const Segment &segment) { return segment.kind == Kind::Break; });
}

void Segments::update() {
    if (delay != player.audioDelay) { delay = player.audioDelay; emit rangesChanged(); }
    int kind = 0;
    for (const auto &segment : std::as_const(found))
        if (visible(segment) && plays(segment)) {
            kind = number(segment.kind);
            playing = segment;
        }
    if (current != kind) { current = kind; emit activeChanged(); }
    if (kind && playing.automatic && !holds(playing, skipped) && (kind == 1 ? autoIntro : kind == 2 ? autoOutro : autoBreak) &&
        !player.paused && !player.clipEditing && !player.abLoop.active() && !player.seekInProgress()) skip();
}

void Segments::skip() {
    if (!current) return;
    const auto segment = playing;
    skipped << middle(segment);
    player.seek(range(segment).second);
    player.save();
    emit player.indicatorRequested("next", segment.kind == Kind::Intro ? tr("Intro skipped") :
                                           segment.kind == Kind::Break ? tr("Break skipped") : tr("Outro skipped"), -1);
}

void Segments::toggle(int kind) {
    if (dismissalKey.isEmpty()) return;
    if (kind == 4) {
        if (current == 4) breaks << middle(playing);
        else breaks.clear();
        QSettings().setValue(dismissalKey + "-breaks", breaks);
    } else {
        hidden ^= kind;
        QSettings().setValue(dismissalKey, hidden);
    }
    emit rangesChanged();
    update();
}
