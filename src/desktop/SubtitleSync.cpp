#include "SubtitleSync.h"
#include "MediaExtraction.h"
#include "Playback.h"
#include <QCryptographicHash>
#include <QFileDialog>
#include <QSettings>
#include <QFutureWatcher>
#include <QTimer>
#include <QtConcurrentRun>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStringTokenizer>
#include <utility>
#include <QUuid>
#include <algorithm>
#include <cmath>
#include <memory>

namespace {
using namespace MediaExtraction;

QString plain(QString text) {
    static const QRegularExpression markup(R"(<[^>]+>|\{\\[^}]*\})");
    return text.remove(markup).replace("&lt;", "<").replace("&gt;", ">").replace("&amp;", "&").simplified();
}

QString folded(const QString &text) {
    static const QRegularExpression accents(R"(\p{M})"), punctuation(R"([^\p{L}\p{N}]+)");
    return text.normalized(QString::NormalizationForm_D).toCaseFolded().remove(accents).replace(punctuation, " ").simplified();
}

// ASS effect times are relative to the dialogue. Scale only timing arguments
// inside override blocks, leaving coordinates, colours and plain text alone.
QString scaleEffects(const QString &text, double rate) {
    static const QRegularExpression block(R"(\{[^}]*\})");
    static const QRegularExpression command(
        R"(\\(?:k|K|kf|ko|kt)(\d+)|\\fad\((\d+),(\d+)\)|)"
        R"(\\fade\([^,]+,[^,]+,[^,]+,(\d+),(\d+),(\d+),(\d+)\)|)"
        R"(\\move\([^,]+,[^,]+,[^,]+,[^,]+,(\d+),(\d+)\)|\\t\((\d+),(\d+),)");
    QString output;
    qsizetype copied = 0;
    auto blocks = block.globalMatch(text);
    while (blocks.hasNext()) {
        const auto part = blocks.next();
        auto tags = command.globalMatch(part.captured());
        while (tags.hasNext()) {
            const auto tag = tags.next();
            for (int i = 1; i <= tag.lastCapturedIndex(); ++i) {
                if (tag.capturedStart(i) < 0) continue;
                bool valid;
                const auto duration = tag.captured(i).toUInt(&valid);
                if (!valid) continue;
                const auto start = part.capturedStart() + tag.capturedStart(i);
                output += text.mid(copied, start - copied) + QString::number(qRound64(duration * rate));
                copied = part.capturedStart() + tag.capturedEnd(i);
            }
        }
    }
    return output + text.mid(copied);
}

// FFmpeg normalizes ASS/SSA to standard ASS event columns. Preserve dialogue
// text, styles and override tags when generating an adjusted track.
QByteArray styledSource(const QByteArray &ass, const SubtitleTiming *timing) {
    QStringList output;
    const auto lines = QString::fromUtf8(ass).remove('\r').split('\n');
    const auto seconds = [](const QString &stamp) {
        const auto fields = stamp.split(':');
        return fields.size() == 3 ? fields[0].toDouble() * 3600 + fields[1].toDouble() * 60 + fields[2].toDouble() : -1.;
    };
    auto format = [](double t) {
        const auto cs = qRound64(t * 100.);
        return QString::asprintf("%lld:%02lld:%02lld.%02lld", cs / 360000, cs / 6000 % 60, cs / 100 % 60, cs % 100);
    };
    int count = 0;
    for (const auto &line : lines) {
        if (!line.startsWith("Dialogue:")) {
            if (timing) output << line;
            continue;
        }
        auto fields = line.split(',');
        if (fields.size() < 10) continue;
        const auto start = seconds(fields[1]), end = seconds(fields[2]);
        if (start < 0 || end <= start) continue;
        if (!timing) {
            auto text = fields.mid(9).join(',').replace("\\N", "\n").replace("\\n", "\n").replace("\\h", " ");
            text.remove(QRegularExpression(R"(\{[^}]*\})"));
            output << QString::number(++count) << fields[1] + " --> " + fields[2] << text << "";
        } else {
            const double a = qMax(0., timing->videoTime(start, start));
            const double b = timing->videoTime(end, start);
            if (b <= 0 || b > 360000000 || !std::isfinite(b) || !std::isfinite(a)) continue;
            fields[1] = format(a); fields[2] = format(qMax(a + .01, b));
            if (timing->rate != 1) {
                const auto dialogue = fields.mid(9).join(',');
                fields.resize(9);
                fields << scaleEffects(dialogue, timing->rate);
            }
            output << fields.join(',');
            ++count;
        }
    }
    return count ? output.join('\n').toUtf8() : QByteArray{};
}
}

SubtitleSync::SubtitleSync(Playback &player, const AudioWaveform &wave) : player(player), wave(wave) {
    QSettings settings;
    suggestFixes = settings.value("subtitles/suggestFixes", true).toBool();
    autoFix = settings.value("subtitles/autoFix", false).toBool();
    connect(&player, &Playback::mediaChanging, this, [this] {
        history.clear();
        audioKey.clear();
        clear();
    });
    connect(&player, &Playback::audioDelayEdited, this, [this](double previous) {
        history.append(Shift{{}, previous});
        emit historyChanged();
    });
    connect(&player, &Playback::mediaReady, this, &SubtitleSync::refresh);
    connect(&player, &Playback::tracksChanged, this, &SubtitleSync::refresh);
    connect(&player, &Playback::changed, this, &SubtitleSync::positionChanged);
    connect(&player, &Playback::subtitleTimingChanged, this, [this] {
        if (committing || key.isEmpty() || key != this->player.subtitleKey) return;
        const auto next = this->player.timing();
        if (next.offset == timing.offset && next.rate == timing.rate && next.shifts == timing.shifts) return;
        history.append(Shift{timing, {}});
        emit historyChanged();
        timing = next;
        anchor.reset();
        setPin(-1);
        if (!timing.shifts.isEmpty() && !cues.isEmpty()) render(timing);
        rebuild();
    });
}

SubtitleSync::~SubtitleSync() {
    stop(extractor);
    stop(listener);
}

void SubtitleSync::setActive(bool value) {
    active = value;
    if (active) { refresh(); positionChanged(); }
}

void SubtitleSync::clear() {
    stop(extractor);
    removeRendered(false);
    cues.clear(); source.clear(); ass.clear();
    key.clear(); label.clear(); search.clear(); message.clear();
    forgetShifts(false);
    searchText.clear(); anchor.reset();
    cancelDetection();
    interactive = false;
    clearFix();
    setPin(-1);
    selection = originalId = -1;
    timing = {};
    requested = false;
    rebuild();
    emit selectionChanged();
    emit sourceChanged();
}

void SubtitleSync::refresh() {
    if (!player.loaded || committing) return;
    if (audioKey != player.audioKey) {
        audioKey = player.audioKey;
        forgetShifts(true);
        // A result for another audio track would be wrong for this one.
        if (detectingDrift) cancelDetection();
    }
    if (key != player.subtitleKey) {
        clear();
        key = player.subtitleKey;
        timing = player.timing();
        const auto track = selectedTrack(player.subtitleTracks);
        // mpv can use just the extension as the title of a matching sidecar.
        const auto title = track["title"].toString().trimmed();
        const auto suffix = QFileInfo(track["external"].toString()).suffix();
        const auto language = track["lang"].toString().trimmed();
        static const QRegularExpression formatOnly(
            R"(^\.?(srt|subrip|ass|ssa|vtt|webvtt|sub|idx|sup|pgs|mov_text)$)",
            QRegularExpression::CaseInsensitiveOption);
        if (!formatOnly.match(title).hasMatch() && title.compare(suffix, Qt::CaseInsensitive) != 0
            && title.compare(track["codec"].toString(), Qt::CaseInsensitive) != 0)
            label = title;
        if (!language.isEmpty() && language != "und" && language.compare(label, Qt::CaseInsensitive) != 0) {
            if (!label.isEmpty()) label += QStringLiteral(" · ");
            label += language;
        }
        originalId = track.value("trackId", -1).toInt();
        emit rowsChanged();
    }
    // Saved scoped shifts require a corrected track even when the panel is closed,
    // and so does a quiet check for a timing fix.
    if (!key.isEmpty() && !requested && (active || !timing.shifts.isEmpty() || wantsSuggestion())) decode();
    else suggest();
}

void SubtitleSync::decode() {
    const auto track = selectedTrack(player.subtitleTracks);
    auto args = input(player.mediaPath(), track, false);
    requested = true;
    if (args.isEmpty()) {
        message = tr("Choose a local text subtitle track.");
        emit rowsChanged();
        return;
    }
    message = tr("Reading subtitles…");
    emit rowsChanged();
    const auto codec = track["codec"].toString().toLower();
    const bool styles = codec == "ass" || codec == "ssa";
    // Transcoding an SRT as UTF-8 can silently drop individual legacy-encoded cues.
    if (SubtitleTiming::isSrtSidecar(track)) args << "-c:s" << "copy";
    extract(this, extractor, args + QStringList{"-f", styles ? "ass" : "srt", "pipe:1"}, [this, styles](const QByteArray &data) {
        if (styles) ass = data;
        source = styles ? styledSource(data, nullptr) : data;
        cues = SubtitleTiming::parseSrt(source);
        for (const auto &cue : std::as_const(cues)) searchText.append(folded(plain(cue.text)));
        message = cues.isEmpty() ? tr("No subtitle lines could be read from this track.") : QString();
        if (!cues.isEmpty() && !timing.shifts.isEmpty() && !render(timing))
            message = tr("Could not apply saved shifts.");
        rebuild();
        suggest();
    });
}

void SubtitleSync::setQuery(const QString &value) {
    if (search == value) return;
    search = value;
    rebuild();
}

void SubtitleSync::rebuild() {
    starts.clear(); visibleRows.clear();
    const auto words = folded(search).split(' ', Qt::SkipEmptyParts);
    for (int i = 0; i < cues.size(); ++i) {
        const auto &cue = cues.at(i);
        const auto start = timing.videoTime(cue.start, cue.start);
        starts.insert(start, i);
        const auto text = plain(cue.text);
        if (!words.isEmpty()) {
            const auto &value = searchText.at(i);
            if (!std::all_of(words.begin(), words.end(), [&](const auto &word) { return value.contains(word); })) continue;
        }
        visibleRows.append(QVariantMap{{"index", i}, {"start", start}, {"end", timing.videoTime(cue.end, cue.start)}, {"text", text}});
    }
    emit rowsChanged();
    positionChanged();
}

// Accept a missing, extra or mistyped character, or a swapped pair.
// Keep short terms literal to avoid swamping the results with false matches.
static bool nearWord(QStringView word, QStringView candidate) {
    if (word.size() < 4 || qAbs(word.size() - candidate.size()) > 1) return false;
    if (word.size() < candidate.size()) std::swap(word, candidate);
    qsizetype i = 0;
    while (i < candidate.size() && word[i] == candidate[i]) ++i;
    if (i == candidate.size()) return true;
    if (word.size() != candidate.size()) return word.sliced(i+1) == candidate.sliced(i);
    if (word.sliced(i+1) == candidate.sliced(i+1)) return true;
    return i+1 < word.size() && word[i] == candidate[i+1] && word[i+1] == candidate[i] &&
           word.sliced(i+2) == candidate.sliced(i+2);
}

QVariantList SubtitleSync::findLines(const QString &text) const {
    const auto words = folded(text).split(' ', Qt::SkipEmptyParts);
    if (words.isEmpty()) return {};
    QVariantList exact, fuzzy;
    for (auto it = starts.cbegin(); it != starts.cend(); ++it) {
        const auto &line = searchText.at(*it);
        bool approximate = false;
        const bool matches = std::all_of(words.begin(), words.end(), [&](const auto &word) {
            if (line.contains(word)) return true;
            if (word.size() < 4) return false;
            approximate = true;
            for (auto part : qTokenize(line, u' '))
                if (nearWord(word, part)) return true;
            return false;
        });
        if (matches) (approximate ? fuzzy : exact).append(QVariantMap{
            {"index", *it}, {"start", it.key()}, {"text", plain(cues.at(*it).text)}});
    }
    return exact + fuzzy;
}

void SubtitleSync::positionChanged() {
    if (!active) return;
    const auto it = starts.upperBound(player.position);
    const int current = it == starts.cbegin() ? -1 : *std::prev(it);
    const double at = current < 0 ? -1 : std::prev(it).key();
    if (current == activeCue && at == latestStart) return;
    activeCue = current;
    latestStart = at;
    emit currentChanged();
}

void SubtitleSync::select(int id) {
    if (id < -1 || id >= cues.size()) return;
    selection = id;
    emit selectionChanged();
}

void SubtitleSync::shift(double delta, bool following) {
    if (key.isEmpty() || !std::isfinite(delta) || qAbs(delta) < .000001) return;
    auto next = timing;
    if (following) {
        if (selection < 0) return;
        next.shiftFollowing(cues[selection].start, delta);
    } else next.offset += delta;
    commit(next);
}

void SubtitleSync::shiftBoth(double delta) {
    if (!player.hasVideo || audioKey.isEmpty() || audioKey != player.audioKey ||
        !std::isfinite(delta) || qAbs(delta) < .000001) return;
    auto next = timing;
    next.offset += delta;
    commit(next, false, player.audioDelay + delta);
}

void SubtitleSync::match(bool second) {
    if (selection < 0) return;
    auto next = timing;
    const auto start = cues[selection].start;
    const double now = player.position;
    if (second) {
        if (!anchor || !next.match(cues[anchor->line].start, anchor->videoTime, start, now)) {
            message = tr("Choose a line farther away and pause when it is spoken.");
            emit rowsChanged();
            return;
        }
        commit(next);
    } else {
        next.rate = 1;
        next.offset = now - start - timing.shift(start);
        if (commit(next)) { anchor = MatchPoint{selection, now}; emit rowsChanged(); }
    }
}

void SubtitleSync::reset() {
    setPin(-1);
    commit({});
}

bool SubtitleSync::stretchBy(int id, double delta) {
    if (id < 0 || id >= cues.size()) return false;
    const auto &cue = cues.at(id);
    return stretch(id, timing.videoTime(cue.start, cue.start) + delta);
}

void SubtitleSync::setDetecting(bool value) {
    if (detectingDrift == value) return;
    detectingDrift = value;
    emit detectingChanged();
}

void SubtitleSync::cancelDetection() {
    ++detection;
    stop(listener);
    listening = false;
    if (detectingDrift && message == tr("Listening to the whole audio track…")) message.clear();
    setDetecting(false);
    emit rowsChanged();
}

void SubtitleSync::detectDrift() {
    if (detectingDrift || cues.isEmpty() || key.isEmpty() || !player.hasVideo) return;
    // A suggestion already found in the background is the same answer.
    if (fixState == FixOffered && suggested) {
        const auto next = *suggested;
        clearFix();
        if (commit(next)) message = suggestedMessage;
        emit rowsChanged();
        return;
    }
    interactive = true;
    setDetecting(true);
    message = tr("Listening to the whole audio track…");
    emit rowsChanged();
    // A quiet detection already reading this track carries on and now reports here.
    if (!listening && !listen()) {
        setDetecting(false);
        interactive = false;
        message = tr("Choose a local audio track to detect drift.");
        emit rowsChanged();
    }
}

bool SubtitleSync::listen() {
    const auto args = input(player.mediaPath(), selectedTrack(player.audioTracks), true);
    if (args.isEmpty()) return false;
    const unsigned request = ++detection;
    listening = true;
    // Stream the track through a speech band filter and keep one power value per
    // 25 ms, so that a feature-length film never sits in memory as samples.
    auto energy = std::make_shared<DriftDetect::Energy>();
    auto *process = listener = new QProcess(this);
    process->setStandardErrorFile(QProcess::nullDevice());
    auto finish = [this, process, energy, request](bool ok) {
        if (listener == process) listener = nullptr;
        process->disconnect();
        process->deleteLater();
        if (request != detection) return;
        energy->feed(process->readAllStandardOutput());
        const auto decibels = energy->decibels();
        if (!ok || decibels.size() < int(120 / DriftDetect::frameSeconds)) {
            listening = false;
            if (!interactive) return;
            interactive = false;
            setDetecting(false);
            message = tr("Couldn't read enough of the audio track to detect drift.");
            emit rowsChanged();
            return;
        }
        fitDrift(decibels, request);
    };
    connect(process, &QProcess::readyReadStandardOutput, this, [process, energy] {
        energy->feed(process->readAllStandardOutput());
    });
    connect(process, &QProcess::errorOccurred, this, [finish](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) finish(false);
    });
    connect(process, &QProcess::finished, this, [finish](int code, QProcess::ExitStatus status) {
        finish(code == 0 && status == QProcess::NormalExit);
    });
    QTimer::singleShot(300000, process, [process] { if (process->state() != QProcess::NotRunning) process->kill(); });
    process->start("ffmpeg", QStringList{"-nostdin", "-v", "error", "-threads", "1", "-protocol_whitelist", "file,pipe"} + args +
        QStringList{"-vn", "-af", "highpass=f=300,lowpass=f=3400,aresample=async=1:first_pts=0", "-ac", "1",
                    "-ar", QString::number(DriftDetect::sampleRate), "-f", "s16le", "pipe:1"});
    return true;
}

void SubtitleSync::fitDrift(const QList<float> &decibels, unsigned request) {
    QList<DriftDetect::Cue> lines;
    lines.reserve(cues.size());
    for (const auto &cue : std::as_const(cues)) lines.append({cue.start, cue.end, timing.shift(cue.start)});
    // The fit works in the audio file's own time. The audio offset moves what is heard.
    const double delay = player.audioDelay;
    std::optional<DriftDetect::Pin> through;
    if (pin) {
        const auto start = cues.at(pin->line).start;
        through = DriftDetect::Pin{start, pin->videoTime - delay, timing.shift(start)};
    }
    auto *watcher = new QFutureWatcher<DriftDetect::Result>(this);
    connect(watcher, &QFutureWatcher<DriftDetect::Result>::finished, this, [this, watcher, request, delay, pinned = through.has_value()] {
        watcher->deleteLater();
        if (request != detection) return;
        listening = false;
        auto result = watcher->result();
        result.offset += delay;
        QString summary;
        const auto next = proposal(result, pinned, summary);
        if (interactive) {
            interactive = false;
            setDetecting(false);
            if (next && commit(*next)) message = summary;
            else if (!next) message = summary;
            emit rowsChanged();
        } else if (next) offerFix(*next, summary);
    });
    watcher->setFuture(QtConcurrent::run([decibels, lines, through] {
        return DriftDetect::detect(DriftDetect::speech(decibels), lines, through);
    }));
}

// The timing a detection result calls for, or none when the current one is as good.
std::optional<SubtitleTiming> SubtitleSync::proposal(const DriftDetect::Result &result, bool pinned, QString &summary) const {
    if (result.outcome == DriftDetect::Outcome::Unclear) {
        summary = tr("Couldn't find a clear timing in the audio. Pin a line and match a second one instead.");
        return {};
    }
    // Any offset from where line ends meet speech ends to where line starts meet
    // speech starts fits the audio: keep the author's lead-in, moving no further than
    // needed. Each stretch between jumps gets the same leeway, so a jump that only
    // brings early lines closer to their words isn't worth fixing.
    const auto placement = DriftDetect::settle(result, timing.offset);
    double moved = placement.offset - timing.offset, furthest = std::abs(moved);
    for (const auto &jump : placement.jumps) furthest = std::max(furthest, std::abs(moved += jump.delta));
    if (std::abs(result.rate - timing.rate) < .0005 && furthest < .3 &&
        std::none_of(placement.jumps.cbegin(), placement.jumps.cend(), [](const auto &jump) { return std::abs(jump.delta) >= .2; })) {
        // Within what onset matching can tell apart from the subtitle author's own timing.
        summary = tr("These subtitles already match the audio.");
        return {};
    }
    auto next = timing;
    const bool drift = std::abs(result.rate - 1) >= .0005;
    next.rate = drift ? result.rate : 1;
    next.offset = placement.offset;
    // Jumps where this release was edited differently become shifts from a line onward.
    for (const auto &jump : placement.jumps) next.shiftFollowing(jump.cueStart, jump.delta);
    const auto jumps = placement.jumps.size();
    summary = drift && jumps ? tr("Drift detected (%1×), with %n jump(s) where this release was edited differently.", nullptr, int(jumps)).arg(next.rate, 0, 'f', 4) :
        drift ? tr("Drift detected (%1×).").arg(next.rate, 0, 'f', 4) :
        jumps ? tr("No drift found. Fixed %n jump(s) where this release was edited differently.", nullptr, int(jumps)) :
        tr("No drift found. The offset now matches the audio.");
    if (pinned) summary += ' ' + tr("The pinned line stayed in place.");
    return next;
}

// Suggestions run on their own only for subtitles nobody has adjusted, in
// videos long enough to tell, and stop for good once dismissed or undone.
QString SubtitleSync::dismissalKey() const {
    return "subtitles/fixDismissed/" + QCryptographicHash::hash((player.mediaPath() + '\n' + key).toUtf8(),
                                                                 QCryptographicHash::Sha256).toHex();
}

bool SubtitleSync::wantsSuggestion() const {
    return suggestFixes && !key.isEmpty() && player.loaded && player.hasVideo && player.duration >= 300 &&
           timing.offset == 0 && timing.rate == 1 && timing.shifts.isEmpty() && fixState == FixNone &&
           !QSettings().value(dismissalKey(), false).toBool();
}

void SubtitleSync::suggest() {
    if (listening || detectingDrift || cues.size() < 40 || !wantsSuggestion()) return;
    interactive = false;
    listen();
}

void SubtitleSync::offerFix(const SubtitleTiming &next, const QString &summary) {
    suggested = next;
    suggestedMessage = summary;
    const double drift = std::abs(next.rate - 1) * 100;
    const auto jumps = next.shifts.size();
    fixSummaryText = drift >= .05 ? tr("These subtitles drift %1% from the audio.").arg(drift, 0, 'f', 1) :
        jumps ? tr("These subtitles jump out of sync in %n place(s).", nullptr, int(jumps)) :
        next.offset < 0 ? tr("These subtitles are %1 s late.").arg(-next.offset, 0, 'f', 1)
                        : tr("These subtitles are %1 s early.").arg(next.offset, 0, 'f', 1);
    fixState = FixOffered;
    emit fixChanged();
    if (autoFix) applyFix();
}

void SubtitleSync::clearFix() {
    if (fixState == FixNone && !suggested) return;
    fixState = FixNone;
    suggested.reset();
    emit fixChanged();
}

void SubtitleSync::applyFix() {
    if (fixState != FixOffered || !suggested) return;
    const auto next = *suggested;
    fixing = true;
    const bool applied = commit(next);
    fixing = false;
    if (!applied) { clearFix(); return; }
    message = suggestedMessage;
    emit rowsChanged();
    suggested.reset();
    fixState = FixApplied;
    emit fixChanged();
    emit player.indicatorRequested("cc", tr("Subtitles fixed"), -1);
    // Offer Undo for a moment, as Skip Intro does for the intro.
    const unsigned request = detection;
    QTimer::singleShot(8000, this, [this, request] {
        if (request == detection && fixState == FixApplied) clearFix();
    });
}

void SubtitleSync::undoFix() {
    if (fixState != FixApplied) return;
    QSettings().setValue(dismissalKey(), true);
    clearFix();
    fixing = true;
    undo();
    fixing = false;
}

void SubtitleSync::dismissFix() {
    if (fixState != FixOffered) return;
    QSettings().setValue(dismissalKey(), true);
    clearFix();
}

void SubtitleSync::setSuggestFixes(bool value) {
    if (suggestFixes == value) return;
    suggestFixes = value;
    QSettings().setValue("subtitles/suggestFixes", value);
    if (!value) {
        if (listening && !interactive) cancelDetection();
        if (fixState == FixOffered) clearFix();
    }
    emit optionsChanged();
    if (value) suggest();
}

void SubtitleSync::setAutoFix(bool value) {
    if (autoFix == value) return;
    autoFix = value;
    QSettings().setValue("subtitles/autoFix", value);
    emit optionsChanged();
}

void SubtitleSync::resetOptions() {
    setSuggestFixes(true);
    setAutoFix(false);
}

QString SubtitleSync::pinText() const {
    return pin && pin->line < cues.size() ? plain(cues.at(pin->line).text) : QString();
}

void SubtitleSync::setPin(int id) {
    if (id < 0 || id >= cues.size()) {
        if (!pin) return;
        pin.reset();
    } else {
        const auto &cue = cues.at(id);
        pin = MatchPoint{id, timing.videoTime(cue.start, cue.start)};
    }
    emit pinChanged();
}

// A changed release speed explains a few percent. Larger rates usually
// come from matching the wrong line, so they are refused.
std::optional<SubtitleTiming> SubtitleSync::stretchedTiming(int id, double videoTime) const {
    if (!pin || id < 0 || id >= cues.size() || id == pin->line || !std::isfinite(videoTime)) return {};
    auto next = timing;
    if (!next.match(cues.at(pin->line).start, pin->videoTime, cues.at(id).start, videoTime) ||
        next.rate < .9 || next.rate > 1.1) return {};
    return next;
}

QVariantMap SubtitleSync::stretched(int id, double videoTime) const {
    const auto next = stretchedTiming(id, videoTime);
    if (!next) return {};
    return {{"rate", next->rate}, {"offset", next->offset}};
}

bool SubtitleSync::stretch(int id, double videoTime) {
    if (!pin || id < 0 || id >= cues.size()) return false;
    const auto next = stretchedTiming(id, videoTime);
    if (!next) {
        message = id == pin->line ? tr("Choose a line other than the pinned one.") :
            qAbs(cues.at(id).start - cues.at(pin->line).start) <= 1 ? tr("Choose a line farther from the pin.") :
            tr("That changes the speed by more than 10%. Check both lines.");
        emit rowsChanged();
        return false;
    }
    if (!commit(*next)) return false;
    message = qAbs(videoTime - pin->videoTime) < 60 ?
        tr("Drift fixed. For better accuracy, use a line farther from the pin.") :
        tr("Drift fixed. Check a line in between.");
    emit rowsChanged();
    return true;
}
void SubtitleSync::forgetShifts(bool audio) {
    // When just one track changes, paired edits remain undoable on the other.
    for (auto &shift : history) {
        if (audio) shift.audio.reset();
        else shift.subtitles.reset();
    }
    history.removeIf([](const Shift &shift) { return !shift.audio && !shift.subtitles; });
    emit historyChanged();
}

void SubtitleSync::applyAudio(double delay) {
    player.record.setDelay(true, audioKey, delay);
    player.applyTiming(true, audioKey);
}

void SubtitleSync::undo() {
    if (!canUndo() || !player.loaded) return;
    const auto target = history.constLast();
    if (target.audio && (audioKey.isEmpty() || audioKey != player.audioKey)) return;
    if (target.subtitles) {
        commit(*target.subtitles, true, target.audio);
        return;
    }
    history.removeLast();
    applyAudio(*target.audio);
    player.save();
    emit historyChanged();
}

bool SubtitleSync::commit(const SubtitleTiming &value, bool undoing, std::optional<double> audio) {
    if (key.isEmpty() || player.subtitleKey != key || !player.loaded || !std::isfinite(value.offset)) return false;
    if (timing.offset == value.offset && timing.rate == value.rate && timing.shifts == value.shifts) {
        anchor.reset();
        emit rowsChanged();
        return true;
    }
    if (!render(value)) {
        message = tr("Could not apply this correction. Original timing retained.");
        emit rowsChanged();
        return false;
    }
    // An edit of your own replaces any timing fix on offer, or still being looked for.
    if (!fixing) {
        clearFix();
        if (listening && !interactive) cancelDetection();
    }
    // Pop only after the renderer accepts the replacement. A failed edit is retryable.
    if (undoing) history.removeLast();
    else history.append(Shift{timing, audio ? std::optional(player.audioDelay) : std::nullopt});
    emit historyChanged();
    timing = value;
    anchor.reset();
    player.record.setSubtitleTiming(key, timing);
    committing = true;
    if (audio) applyAudio(*audio);
    if (timing.shifts.isEmpty()) player.applyTiming(false, key);
    else {
        player.subtitleDelay = timing.offset;
        emit player.changed();
    }
    player.save();
    committing = false;
    message.clear();
    rebuild();
    return true;
}

QByteArray SubtitleSync::contents(const SubtitleTiming &value, bool styles) const {
    return styles ? styledSource(ass, &value) : value.retimeSrt(source, 0, 360000000);
}

void SubtitleSync::removeRendered(bool restore) {
    if (player.renderedSubtitleId < 0) return;
    if (restore && originalId > 0)
        mpv_set_property_string(player.handle(), "sid", QByteArray::number(originalId).constData());
    player.command({"sub-remove", QString::number(player.renderedSubtitleId)});
    player.renderedSubtitleId = -1;
    if (!renderedPath.isEmpty()) QFile::remove(renderedPath);
    renderedPath.clear();
}

bool SubtitleSync::render(const SubtitleTiming &value) {
    if (value.shifts.isEmpty()) {
        removeRendered(true);
        return true;
    }
    const auto data = contents(value, styled());
    if (data.isEmpty() || !directory.isValid()) return false;
    // Close the file handle before mpv reopens it, including on Windows.
    const auto name = directory.filePath(QUuid::createUuid().toString(QUuid::Id128) + (styled() ? ".ass" : ".srt"));
    QSaveFile file(name);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) return false;
    const auto path = name.toUtf8();
    const char *command[] = {"sub-add", path.constData(), "select", nullptr};
    if (mpv_command(player.handle(), command) < 0) {
        QFile::remove(name);
        return false;
    }
    int64_t selected = -1;
    if (mpv_get_property(player.handle(), "sid", MPV_FORMAT_INT64, &selected) < 0 || selected <= 0 || selected == originalId)
        return false;
    removeRendered(false);
    player.renderedSubtitleId = int(selected);
    renderedPath = name;
    mpv_set_property_string(player.handle(), "sub-speed", "1");
    mpv_set_property_string(player.handle(), "sub-delay", "0");
    return true;
}

void SubtitleSync::exportFile(bool preserveStyle) {
    if (cues.isEmpty() || (preserveStyle && !styled())) return;
    const auto originalKey = key;
    const auto media = QFileInfo(player.mediaPath());
    const auto ext = preserveStyle ? ".synced.ass" : ".synced.srt";
    const auto path = QFileDialog::getSaveFileName(nullptr, tr("Export synced subtitles"), media.dir().filePath(media.completeBaseName() + ext));
    if (path.isEmpty() || key != originalKey || QFileInfo(player.mediaPath()) != media) return;
    message = exportTo(path, preserveStyle && !path.endsWith(".srt", Qt::CaseInsensitive))
        ? tr("Saved %1").arg(QFileInfo(path).fileName()) : tr("Could not save subtitles.");
    emit rowsChanged();
}

bool SubtitleSync::exportTo(const QString &path, bool preserveStyle) const {
    if (cues.isEmpty() || (preserveStyle && !styled()) || QFileInfo(path) == QFileInfo(player.mediaPath())) return false;
    for (const auto &track : player.subtitleTracks) {
        const auto original = track.toMap().value("external").toString();
        if (!original.isEmpty() && QFileInfo(original) == QFileInfo(path)) return false;
    }
    const auto data = contents(timing, preserveStyle);
    QSaveFile out(path);
    return !data.isEmpty() && out.open(QIODevice::WriteOnly) && out.write(data) == data.size() && out.commit();
}

QVariantList SubtitleSync::range(double start, double span) const {
    QVariantList result;
    for (auto it = starts.cbegin(); it != starts.cend() && it.key() < start + span; ++it) {
        const auto &cue = cues.at(*it);
        const auto end = timing.videoTime(cue.end, cue.start);
        if (end <= start) continue;
        result.append(QVariantMap{{"index", *it}, {"start", it.key()}, {"end", end},
                                  {"sourceStart", cue.start}, {"sourceEnd", cue.end},
                                  {"shift", timing.shift(cue.start)}, {"text", plain(cue.text)}});
    }
    return result;
}

double SubtitleSync::snap(double delta, double tolerance, bool snapToAudio) const {
    if (selection < 0 || selection >= cues.size()) return delta;
    const auto &cue = cues.at(selection);
    double adjustment = 0;
    for (const auto edge : {cue.start, cue.end}) {
        const auto at = timing.videoTime(edge, cue.start) + delta;
        auto consider = [&](double time) {
            if (qAbs(time - at) < tolerance) {
                tolerance = qAbs(time - at);
                adjustment = time - at;
            }
        };
        consider(player.position);
        // When both tracks move, the waveform is no longer a fixed target.
        if (snapToAudio) for (const double sound : wave.soundsAround(at)) consider(sound);
    }
    return delta + adjustment;
}
