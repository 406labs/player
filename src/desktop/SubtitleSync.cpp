#include "SubtitleSync.h"
#include "Playback.h"
#include <QFileDialog>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStringTokenizer>
#include <utility>
#include <QUuid>
#include <QtEndian>
#include <algorithm>
#include <cmath>

namespace {
QVariantMap selectedTrack(const QVariantList &tracks) {
    for (const auto &item : tracks)
        if (item.toMap()["selected"].toBool()) return item.toMap();
    return {};
}

QStringList input(const QString &media, const QVariantMap &track, bool audio) {
    const auto external = track["external"].toString();
    const auto source = external.isEmpty() ? media : external;
    const int stream = track.value("stream", -1).toInt();
    if (!QFileInfo(source).isFile() || (external.isEmpty() && stream < 0)) return {};
    return {"-i", source, "-map", external.isEmpty() ? QString("0:%1").arg(stream) : audio ? "0:a:0" : "0:s:0"};
}

void stop(QProcess *&process) {
    if (!process) return;
    process->disconnect();
    if (process->state() != QProcess::NotRunning) {
        QObject::connect(process, &QProcess::finished, process, &QObject::deleteLater);
        process->kill();
    } else process->deleteLater();
    process = nullptr;
}

// One bounded, cancellable child for each source. Disconnected completions cannot
// publish old cues or peaks after a file/track change.
template<typename Done>
void extract(QObject *owner, QProcess *&slot, const QStringList &args, Done done, int timeoutMs = 45000) {
    stop(slot);
    auto *task = slot = new QProcess(owner);
    auto finish = [task, &slot, done](bool ok) {
        slot = nullptr;
        task->disconnect();
        task->deleteLater();
        done(ok ? task->readAllStandardOutput() : QByteArray());
    };
    task->setStandardErrorFile(QProcess::nullDevice());
    QObject::connect(task, &QProcess::errorOccurred, owner, [finish](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) finish(false);
    });
    QObject::connect(task, &QProcess::finished, owner, [finish](int code, QProcess::ExitStatus status) {
        finish(code == 0 && status == QProcess::NormalExit);
    });
    QObject::connect(task, &QProcess::readyReadStandardOutput, task, [task] {
        if (task->bytesAvailable() > 24 * 1024 * 1024) task->kill();
    });
    QTimer::singleShot(timeoutMs, task, [task] { if (task->state() != QProcess::NotRunning) task->kill(); });
    task->start("ffmpeg", QStringList{"-nostdin", "-v", "error", "-threads", "1", "-protocol_whitelist", "file,pipe"} + args);
}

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

SubtitleSync::SubtitleSync(Playback &player) : player(player) {
    connect(&player, &Playback::mediaChanging, this, &SubtitleSync::clear);
    connect(&player, &Playback::mediaReady, this, &SubtitleSync::refresh);
    connect(&player, &Playback::tracksChanged, this, &SubtitleSync::refresh);
    connect(&player, &Playback::changed, this, &SubtitleSync::positionChanged);
    connect(&player, &Playback::subtitleTimingChanged, this, [this] {
        if (committing || key.isEmpty() || key != this->player.subtitleKey) return;
        const auto next = this->player.timing();
        if (next.offset == timing.offset && next.rate == timing.rate && next.shifts == timing.shifts) return;
        history.append(timing);
        timing = next;
        anchor.reset();
        if (!timing.shifts.isEmpty() && !cues.isEmpty()) render(timing);
        rebuild();
    });
    debounce.setSingleShot(true);
    connect(&debounce, &QTimer::timeout, this, &SubtitleSync::decodeWave);
}

SubtitleSync::~SubtitleSync() {
    stop(extractor);
    stop(audio);
}

void SubtitleSync::setActive(bool value) {
    active = value;
    if (!active) stopWaveform();
    else { refresh(); positionChanged(); }
}

void SubtitleSync::stopWaveform() {
    desiredSpan = 0;
    cancelWaveRequest();
}

void SubtitleSync::cancelWaveRequest() {
    debounce.stop();
    stop(audio);
    pendingWave.reset();
}

void SubtitleSync::clear() {
    stop(extractor);
    stopWaveform();
    removeRendered(false);
    cues.clear(); source.clear(); ass.clear();
    key.clear(); label.clear(); search.clear(); message.clear();
    history.clear(); searchText.clear(); anchor.reset();
    waveCache.clear(); audioKey.clear(); waveMessage.clear();
    selection = originalId = -1;
    timing = {};
    requested = false;
    rebuild();
    emit selectionChanged();
    emit waveformChanged();
    emit sourceChanged();
}

void SubtitleSync::refresh() {
    if (!player.loaded || committing) return;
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
    if (active && audioKey != player.audioKey && desiredSpan > 0) waveform(desiredStart, desiredSpan);
    // Saved scoped shifts require a corrected track even when the panel is closed.
    if (!key.isEmpty() && !requested && (active || !timing.shifts.isEmpty())) decode();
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
    if (delay != player.audioDelay && desiredSpan > 0) waveform(desiredStart, desiredSpan);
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

void SubtitleSync::reset() { commit({}); }
void SubtitleSync::undo() {
    if (!canUndo()) return;
    const auto target = history.constLast();
    commit(target, true);
}

bool SubtitleSync::commit(const SubtitleTiming &value, bool undoing) {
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
    // Pop only after the renderer accepts the replacement. A failed edit is retryable.
    if (undoing) history.removeLast();
    else history.append(timing);
    timing = value;
    anchor.reset();
    player.record.setSubtitleTiming(key, timing);
    committing = true;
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

void SubtitleSync::waveform(double start, double span) {
    if (!active || !std::isfinite(start) || !std::isfinite(span) || span <= 0 || !std::isfinite(player.audioDelay)) return;
    desiredStart = qMax(0., start);
    desiredSpan = std::clamp(span, 2., 120.);
    if (audioKey != player.audioKey || delay != player.audioDelay) {
        cancelWaveRequest();
        audioKey = player.audioKey;
        delay = player.audioDelay;
        waveCache.clear();
        waveMessage.clear();
        emit waveformChanged();
    }
    if (audioKey.isEmpty()) {
        waveMessage = tr("Choose an audio track to see a waveform.");
        emit waveformChanged();
        return;
    }
    // Keep the most recently used buffer visible while fetching the next one.
    const double from = desiredStart - delay, to = from + desiredSpan;
    const double margin = desiredSpan / 4;
    for (auto i = waveCache.size(); i > 0; --i) {
        const auto range = waveCache.at(i - 1).range;
        if (!range.covers(from, to)) continue;
        const bool changed = i != waveCache.size();
        if (changed) waveCache.move(i - 1, waveCache.size() - 1);
        if (range.covers(from - margin, to + margin)) {
            cancelWaveRequest();
            const bool notify = changed || !waveMessage.isEmpty();
            waveMessage.clear();
            if (notify) emit waveformChanged();
            return;
        }
        if (changed) emit waveformChanged();
        break;
    }
    if (pendingWave && pendingWave->covers(from, to)) return;
    cancelWaveRequest();
    pendingWave = WaveRange{std::floor(qMax(0., from - desiredSpan) / 15.) * 15.,
                            std::clamp(desiredSpan * 3 + 15, 60., 390.)};
    debounce.start(120);
}

void SubtitleSync::decodeWave() {
    if (!pendingWave) return;
    const auto args = input(player.mediaPath(), selectedTrack(player.audioTracks), true);
    if (args.isEmpty()) {
        pendingWave.reset();
        waveMessage = tr("Select a local audio track.");
        emit waveformChanged();
        return;
    }
    const auto range = *pendingWave;
    waveMessage = tr("Reading audio…");
    emit waveformChanged();
    extract(this, audio, QStringList{"-ss", QString::number(range.sourceStart, 'f', 3)} + args +
            QStringList{"-t", QString::number(range.length), "-vn", "-ac", "1", "-ar", "8000", "-f", "s16le", "pipe:1"},
            [this, range](const QByteArray &data) {
        pendingWave.reset();
        WaveBuffer buffer{range, {}, {}};
        auto &bins = buffer.bins;
        bins.reserve(data.size() / 160);
        // One absolute peak per 10 ms. Keep only these and the loud edges for snapping.
        double peak = 0;
        for (qsizetype offset = 0; offset + 160 <= data.size(); offset += 160) {
            double value = 0;
            for (int j = 0; j < 160; j += 2)
                value = qMax(value, std::abs(int(qFromLittleEndian<qint16>(data.constData() + offset + j))) / 32768.);
            bins.append(value);
            peak = qMax(peak, value);
        }
        int quiet = 5;
        for (int i = 0; i < bins.size(); ++i) {
            if (bins.at(i) < qMax(.025, peak * .18)) ++quiet;
            else {
                if (quiet >= 5) buffer.onsets.append(range.sourceStart + delay + .01 * i);
                quiet = 0;
            }
        }
        if (bins.isEmpty()) {
            waveMessage = tr("No audio waveform in this range. Try another section or audio track.");
        } else {
            waveCache.append(std::move(buffer));
            if (waveCache.size() > 4) waveCache.removeFirst();
            waveMessage.clear();
        }
        emit waveformChanged();
    }, 10000);
}

QVariantList SubtitleSync::peaks(double start, double span, int count) const {
    QVariantList result;
    if (waveCache.isEmpty() || !std::isfinite(start) || !std::isfinite(span) || span <= 0) return result;
    const auto &buffer = waveCache.constLast();
    const auto &bins = buffer.bins;
    count = std::clamp(count, 1, 2000);
    const double step = span * 100 / count;
    const double begin = (start - buffer.range.sourceStart - delay) * 100;
    for (int i = 0; i < count; ++i) {
        double peak = 0;
        const auto from = int(std::clamp(std::floor(begin + i * step), 0., double(bins.size())));
        const auto to = int(std::clamp(std::ceil(begin + (i + 1) * step), 0., double(bins.size())));
        for (int j = from; j < to; ++j) peak = qMax(peak, bins.at(j));
        result.append(peak);
    }
    return result;
}

QVariantList SubtitleSync::range(double start, double span) const {
    QVariantList result;
    for (auto it = starts.cbegin(); it != starts.cend() && it.key() < start + span; ++it) {
        const auto &cue = cues.at(*it);
        const auto end = timing.videoTime(cue.end, cue.start);
        if (end <= start) continue;
        result.append(QVariantMap{{"index", *it}, {"start", it.key()}, {"end", end},
                                  {"sourceStart", cue.start}, {"text", plain(cue.text)}});
    }
    return result;
}

double SubtitleSync::snap(double delta, double tolerance) const {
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
        if (waveCache.isEmpty()) continue;
        const auto &onsets = waveCache.constLast().onsets;
        const auto it = std::lower_bound(onsets.cbegin(), onsets.cend(), at);
        if (it != onsets.cend()) consider(*it);
        if (it != onsets.cbegin()) consider(*std::prev(it));
    }
    return delta + adjustment;
}
