#include "Segments.h"
#include "Playback.h"
#include <QDir>
#include <QLocale>
#include <QSettings>
#include <algorithm>

using EpisodeAudio::Kind;
using EpisodeAudio::Segment;
using EpisodeAudio::Span;

// The first two are in saved settings.
static int number(Kind kind) { return kind == Kind::Intro ? 1 : kind == Kind::Outro ? 2 : 4; }
// Its edges can move a little when another episode is compared, so the middle stands for a segment. Two of them never
// overlap, so a time inside one belongs to no other.
static double middle(const Segment &segment) { return (segment.span.first + segment.span.second) / 2; }
static bool holds(const Segment &segment, double time) { return time >= segment.span.first && time < segment.span.second; }
static bool holds(const Segment &segment, const QVariantList &times) {
    return std::any_of(times.cbegin(), times.cend(), [&](const QVariant &time) { return holds(segment, time.toDouble()); });
}
static bool same(const Segment &a, const Segment &b) { return holds(a, middle(b)) || holds(b, middle(a)); }

// The selected audio track, if it's in the file itself.
static EpisodeAudio::Track selectedTrack(const Playback &player) {
    EpisodeAudio::Track audio;
    audio.count = 0;
    for (const auto &item : player.audioTracks) {
        const auto track = item.toMap();
        if (!track["external"].toString().isEmpty()) continue;
        if (track["selected"].toBool()) {
            audio.stream = track.value("stream",-1).toInt();
            audio.language = track["lang"].toString();
            audio.ordinal = audio.count;
        }
        ++audio.count;
    }
    return audio;
}

Segments::Segments(Playback &p, const QString &root) : player(p) {
    queue.setMaxThreadCount(1);
    queue.setThreadPriority(QThread::LowPriority);
    if (!root.isEmpty()) {
        cache = root + "/signatures-v3";
        older = root + "/signatures-v2";
        // The first version ignored gaps in the audio, so its times can be wrong.
        queue.start([old = root + "/signatures-v1"] {
            EpisodeAudio::trim(old, 0);
            QDir().rmdir(old);
        });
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
        restart();
        maintain(false);
        key.clear();
        detect();
    });
    connect(&p, &Playback::mediaChanging, this, [this] {
        restart();
        found.clear();
        latest.clear();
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
    connect(&p, &Playback::upcomingChanged, this, &Segments::prepareNext);
    if (!cache.isEmpty() && limit) queue.start([older = older, cache = cache] { EpisodeAudio::convert(older, cache); });
    maintain(false);
}

Segments::~Segments() {
    restart();
    queue.waitForDone();
}

unsigned Segments::restart() {
    ready = false;
    prepared.clear();
    ++preparation;
    return ++generation;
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
    restart();
    maintain(true);
}

void Segments::assume(const QString &path, const QList<Segment> &known) {
    assumed[path] = known;
    key.clear();
    detect();
}

void Segments::receive(const QList<Segment> &segments, bool settled) {
    latest = segments;
    if (settled && found != segments) {
        auto now = segments;
        for (auto &segment : now) {
            if (waits(segment)) segment = playing;
            else if (!found.contains(segment)) correct(segment);
        }
        found = now;
        emit rangesChanged();
    }
    update();
}

void Segments::detect() {
    if (!player.loaded || !player.hasVideo || player.duration <= 0) return;
    const auto audio = selectedTrack(player);
    const auto path = player.mediaPath();
    const auto next = QString::number(audio.stream) + "|" + player.episodes.join('\n');
    if (next == key) return;
    key = next;
    stream = audio.stream;
    const unsigned request = restart();
    dismissalKey = EpisodeAudio::dismissalKey(path, player.media.size, player.media.modified);
    const QSettings settings;
    hidden = settings.value(dismissalKey, 0).toInt();
    breaks = settings.value(dismissalKey + "-breaks").toList();
    found = latest = assumed.value(path);
    emit rangesChanged();
    update();
    if (stream < 0 || player.duration < 100 || assumed.contains(path) || ((!limit || cache.isEmpty()) && player.episodes.size()<2)) return;
    queue.start([this, request, listed = player.listedPath(), audio, duration = player.duration, start = player.startTime(),
                 files = player.episodes, budget = limit] {
        if (request != generation) return;
        const auto publish = [this, request](const QList<Segment> &segments, bool settled) {
            QMetaObject::invokeMethod(this, [this, segments, settled, request] {
                if (request == generation) receive(segments, settled);
            });
        };
        const auto segments = EpisodeAudio::analyze(listed, audio, duration, files, budget ? cache : QString(), generation, request, start, publish);
        publish(segments, true);
        const auto count = EpisodeAudio::trim(cache, budget * 1000000LL, older);
        QMetaObject::invokeMethod(this, [this, request, count, audio, any = !segments.isEmpty()] {
            if (request != generation) return;
            bytes = count;
            emit usedChanged();
            track = audio;
            ready = any;
            prepareNext();
        });
    });
}

// An intro can begin with the file, so its times have to be known before it's opened.
void Segments::prepareNext() {
    const auto path = player.upcoming;
    if (!ready || busy || !limit || cache.isEmpty() || path.isEmpty() || tried.contains(path)) return;
    tried << path;
    prepared = path;
    queue.start([this, request = ++preparation, path, audio = track, files = player.episodes] {
        EpisodeAudio::prepare(path, audio, files, cache, preparation, request);
        QMetaObject::invokeMethod(this, [this, request] { if (request == preparation) prepared.clear(); });
    });
    maintain(false);
}

void Segments::setBusy(bool value) {
    if (busy == value) return;
    busy = value;
    if (!busy) { prepareNext(); return; }
    ++preparation;
    prepared.clear();
}

bool Segments::visible(const Segment &segment) const {
    return segment.kind == Kind::Break ? !holds(segment, breaks) : !(hidden & number(segment.kind));
}

Span Segments::range(const Segment &segment) const {
    return {qMax(0., segment.span.first + (segment.startCut ? 0 : delay)), qMin(player.duration, segment.span.second + (segment.endCut ? 0 : delay))};
}

bool Segments::plays(const Segment &segment, bool early) const {
    // A frame can be a rounding error before the cut that it starts, also after a skip. With a variable frame rate,
    // the next one can come much sooner than the frame rate says.
    constexpr double rounding = .002;
    // Early means from the last frame before the segment on.
    const double before = early && player.frameRate() > 0 ? qMax(rounding, 1.5/player.frameRate()) : rounding;
    const auto span = range(segment);
    return player.position >= span.first - (segment.startCut ? before : 0) &&
           player.position < span.second - (segment.endCut ? rounding : 0);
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

// Better times for a segment that is there already. What is known about it moves along, or it would end up in the
// segment next to it.
bool Segments::correct(const Segment &segment) {
    const auto old = std::find_if(found.begin(), found.end(), [&](const Segment &one) { return same(one, segment); });
    if (old == found.end()) return false;
    const auto move = [&](QVariantList &times) {
        bool moved = false;
        for (auto &time : times) if (holds(*old, time.toDouble())) { time = middle(segment); moved = true; }
        return moved;
    };
    move(skipped);
    if (old->kind == Kind::Break && move(breaks)) QSettings().setValue(dismissalKey + "-breaks", breaks);
    *old = segment;
    return true;
}

// Better times never take away a button that shows. They wait until they have it too, or until playback has left the old ones.
bool Segments::waits(const Segment &segment) const {
    return current && same(playing, segment) && plays(playing, false) && !plays(segment, false);
}

void Segments::update() {
    if (delay != player.audioDelay) {
        delay = player.audioDelay;
        // Another audio track comes with a delay of its own, before detect() clears what was found in the last one.
        if (selectedTrack(player).stream != stream) {
            found.clear();
            latest.clear();
            key.clear();
        }
        emit rangesChanged();
    }
    // Only a new mark waits for the others. One that plays doesn't, and neither do better times for one that is there.
    for (const auto &segment : std::as_const(latest)) {
        if (found.contains(segment) || waits(segment)) continue;
        if (!correct(segment)) {
            if (!plays(segment, true)) continue;
            found << segment;
        }
        std::sort(found.begin(), found.end(), [](const Segment &a, const Segment &b) { return a.span.first < b.span.first; });
        emit rangesChanged();
    }
    const bool still = player.paused || player.clipEditing || player.abLoop.active() || player.seekInProgress() || player.lookingUp();
    int kind = 0;
    bool skips = false;
    for (const auto &segment : std::as_const(found)) {
        const bool automatic = segment.kind == Kind::Intro ? autoIntro : segment.kind == Kind::Break ? autoBreak : autoOutro;
        const bool now = automatic && !still && !holds(segment, skipped);
        // The button is there from the first frame on. A skip starts at the last frame of the scene, because any
        // later would show a moment of the segment.
        if (!visible(segment) || !plays(segment, now)) continue;
        kind = number(segment.kind);
        playing = segment;
        skips = now;
    }
    if (current != kind) { current = kind; emit activeChanged(); }
    if (skips) skip();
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
