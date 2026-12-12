#include "EpisodeAudio.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QtEndian>
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>

namespace EpisodeAudio {
namespace {
constexpr int fps = 8, samples = 512;
using Complex = std::complex<float>;
using Spectrum = std::array<Complex, samples>;
struct Transform {
    Spectrum roots;
    std::array<float, samples> window;
    std::array<int, samples> reversed{};
    Transform() {
        for (int i = 0; i < samples; ++i) {
            roots[i] = std::polar(1.f, -6.283185307f * i / samples);
            window[i] = .5f * (1 - roots[i].real());
            for (int j = 1; j < samples; j *= 2)
                reversed[i] = reversed[i] * 2 + ((i & j) ? 1 : 0);
        }
    }
    void run(const char *pcm, Spectrum &bins) const {
        for (int j = 0; j < samples; ++j)
            bins[reversed[j]] = window[j] * qFromLittleEndian<qint16>(pcm + j * 2);
        for (int half = 1; half < samples; half *= 2)
            for (int start = 0; start < samples; start += 2 * half)
                for (int j = 0; j < half; ++j) {
                    auto &a = bins[start + j], &b = bins[start + half + j];
                    const auto product = b * roots[j * samples / (half * 2)];
                    b = a - product;
                    a += product;
                }
    }
};
QString digest(const QString &s) {
    return QCryptographicHash::hash(s.toUtf8(), QCryptographicHash::Sha256).toHex();
}
}

// A local, versioned signature. One bit per band records changes in spectral
// energy. It uses the shipped ffmpeg on all three platforms and stores no PCM.
Words fingerprint(const QByteArray &pcm) {
    static const Transform transform;
    Spectrum bins;
    Words result;
    std::array<float,32> previous{};
    for (int start = 0; start + samples * 2 <= pcm.size(); start += samples * 2) {
        transform.run(pcm.constData() + start, bins);
        quint32 word = 0;
        float total = 0;
        for (int band = 0; band < 32; ++band) {
            float energy = 0;
            for (int j = 0; j < 7; ++j) energy += std::norm(bins[5 + band * 7 + j]);
            if (energy > previous[band]) word |= quint32(1) << band;
            previous[band] = energy;
            total += energy;
        }
        result.append(total < 1e7f ? 0 : word);
    }
    return result;
}

Span match(const Words &a, const Words &b, bool ending) {
    // Vote for offsets with matching half-words. Ignore silence and tones.
    QHash<unsigned, QList<int>> locations;
    for (int j = 0; j < b.size(); ++j) if (b[j]) {
        for (unsigned key : {b[j] & 65535u, (b[j] >> 16) | 65536u})
            if (locations[key].size() < 40) locations[key].append(j);
    }
    QHash<int,int> votes;
    for (int i = 0; i < a.size(); i += 2) if (a[i]) {
        for (unsigned key : {a[i] & 65535u, (a[i] >> 16) | 65536u}) {
            auto it = locations.constFind(key);
            if (it != locations.cend() && it->size() < 40)
                for (int j : *it) ++votes[i-j];
        }
    }
    auto offsets = votes.keys();
    std::sort(offsets.begin(), offsets.end(), [&](int x, int y) { return votes.value(x) > votes.value(y); });
    Span best{};
    for (int offset : offsets.mid(0, 12)) {
        if (votes.value(offset) < 5) break;
        int first = -1, last = -1, strong = 0;
        const int lo = std::max(0, offset), hi = std::min<int>(a.size(), b.size() + offset);
        auto consider = [&] {
            const int length = last - first + 1;
            if (first < 0 || length < 28 * fps || length > (ending ? 300 : 180) * fps ||
                length + 15 * fps > std::min(a.size(), b.size()) || strong < length * .85 ||
                (ending && first < lo + fps)) return;
            if (last >= hi - fps && (!ending || hi != a.size() || hi - offset != b.size())) return;
            QSet<quint32> distinct(a.cbegin()+first, a.cbegin()+last+1);
            if (distinct.size() < 150) return;
            Span next{double(first) / fps, double(last + 1) / fps};
            if (best.second && (std::abs(best.first-next.first) > 3 || std::abs(best.second-next.second) > 3))
                best = {-1, -1}; // More than one plausible common segment.
            else if (best.first >= 0) best = next;
        };
        for (int i = lo; i < hi; ++i) {
            const auto other = b[i-offset];
            if (a[i] && other && qPopulationCount(a[i] ^ other) <= 8) {
                if (first < 0) first = i;
                last = i;
                ++strong;
            } else if (first >= 0 && i-last > fps) {
                consider();
                first = -1;
                strong = 0;
            }
        }
        consider();
    }
    return best.first >= 0 ? best : Span{};
}

qint64 trim(const QString &cache, qint64 limit) {
    if (cache.isEmpty()) return 0;
    qint64 used = 0;
    for (const auto &item : QDir(cache).entryInfoList({"*.sig"}, QDir::Files | QDir::NoSymLinks, QDir::Time)) {
        if (used + item.size() > limit && QFile::remove(item.filePath())) continue;
        used += item.size();
    }
    return used;
}

Result analyze(const QString &path, int ordinal, double duration, QStringList files,
               const QString &cache, const std::atomic_uint &generation, unsigned request) {
    auto cancelled = [&] { return generation.load() != request; };
    auto run = [&](const QString &command, const QStringList &args) {
        QProcess process;
        process.setStandardErrorFile(QProcess::nullDevice());
        process.start(command, args);
        if (!process.waitForStarted(3000)) return QByteArray{};
        for (int tick = 0; !cancelled() && tick < 600; ++tick) {
            if (process.waitForFinished(100) || process.state() == QProcess::NotRunning) {
                if (!cancelled() && process.exitCode() == 0 && process.exitStatus() == QProcess::NormalExit)
                    return process.readAllStandardOutput();
                return QByteArray{};
            }
        }
        process.kill();
        process.waitForFinished();
        return QByteArray{};
    };
    const QFileInfo current(path);
    const int index = files.indexOf(current.fileName());
    if (index < 0) return {};
    QStringList nearby;
    static const QRegularExpression episode(R"((?:[ ._-]s(\d{1,2})e\d+|[ ._-](\d{1,2})x\d+| - \d+|episode[ ._-]*\d+))", QRegularExpression::CaseInsensitiveOption);
    auto series = [](const QString &name) {
        auto m = episode.match(name);
        return m.hasMatch() ? name.left(m.capturedStart()).toLower() + "|" + m.captured(1) + m.captured(2) : QString();
    };
    const auto group = series(current.fileName());
    for (int delta = 1; delta < files.size() && nearby.size() < 3; ++delta)
        for (int other : {index - delta, index + delta}) {
            if (other < 0 || other >= files.size() || series(files[other]) != group) continue;
            auto ref = QFileInfo(current.dir(), files[other]).canonicalFilePath();
            if (!ref.isEmpty() && ref != path && !nearby.contains(ref)) nearby.append(ref);
        }
    if (nearby.isEmpty()) return {};
    auto signature = [&](const QString &name, double start, double seconds) {
        const QFileInfo info(name);
        const auto key = digest(QString("v1:%1:%2:%3:%4:%5:%6").arg(info.size()).arg(info.lastModified().toMSecsSinceEpoch())
                                .arg(ordinal).arg(start,0,'f',3).arg(seconds,0,'f',3).arg(name));
        const QString file = QDir(cache).filePath(key + ".sig");
        if (!cache.isEmpty()) {
            QFile input(file);
            if (input.open(QIODevice::ReadWrite | QIODevice::ExistingOnly) && input.size() > 0 &&
                input.size() <= 900 * fps * 4 && input.size() % 4 == 0) {
                Words words(input.size() / 4);
                if (input.read(reinterpret_cast<char *>(words.data()), input.size()) == input.size()) {
                    input.setFileTime(QDateTime::currentDateTimeUtc(), QFileDevice::FileModificationTime);
                    return words;
                }
            }
        }
        if (cancelled()) return Words{};
        auto pcm = run("ffmpeg", {"-v","error","-nostdin","-ss",QString::number(start,'f',3),"-threads","1",
            "-protocol_whitelist","file,pipe","-i",name,"-map","0:a:" + QString::number(ordinal),
            "-t",QString::number(seconds,'f',3),"-vn","-ac","1","-ar","4096","-f","s16le","pipe:1"});
        if (pcm.isEmpty() || cancelled()) return Words{};
        auto words = fingerprint(pcm);
        if (!cache.isEmpty() && !words.isEmpty() && !cancelled() && QDir().mkpath(cache)) {
            QSaveFile output(file);
            if (output.open(QIODevice::WriteOnly) &&
                output.write(reinterpret_cast<const char *>(words.constData()), words.size()*4) == words.size()*4)
                output.commit();
        }
        return words;
    };
    Result result;
    QHash<QString,double> lengths;
    for (bool ending : {false,true}) {
        const auto start = [ending](double seconds) { return ending ? std::max(seconds / 2., seconds - 600) : 0.; };
        const auto length = [ending](double seconds) { return ending ? std::min(600., seconds / 2.) : std::min(900., seconds / 2.); };
        auto a = signature(path, start(duration), length(duration));
        if (a.isEmpty() || cancelled()) continue;
        for (const auto &ref : nearby) {
            if (cancelled()) return {};
            if (!lengths.contains(ref))
                lengths[ref] = run("ffprobe", {"-v","error","-protocol_whitelist","file,pipe","-show_entries","format=duration",
                    "-of","csv=p=0",ref}).trimmed().toDouble();
            double other = lengths.value(ref);
            if (!std::isfinite(other) || other < 100) continue;
            auto b = signature(ref, start(other), length(other));
            auto span = match(a,b,ending);
            if (span.second && match(b,a,ending).second) {
                const double base = start(duration);
                auto &segment = ending ? result.ending : result.opening;
                segment = Span(span.first + base, span.second + base);
                break;
            }
        }
    }
    return result;
}
}
