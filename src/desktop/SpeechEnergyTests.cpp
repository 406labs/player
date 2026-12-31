#include "SpeechEnergy.h"
#include <QCoreApplication>
#include <QDebug>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QtEndian>
#include <cmath>

#define CHECK(test) do { if (!(test)) { qCritical() << __LINE__ << #test; return 1; } } while (false)

// 150 seconds of 8 kHz mono, with a tone for half of every few seconds.
static bool wave(const QString &path, double pitch, int seconds = 150) {
    constexpr int rate = 8000;
    QByteArray samples(rate * seconds * 2, Qt::Uninitialized);
    for (int i = 0; i < rate * seconds; ++i) {
        const double t = double(i) / rate;
        const double level = std::fmod(t, 3.) < 1.5 ? 12000 * std::sin(2 * 3.14159265358979 * pitch * t) : 0;
        qToLittleEndian<qint16>(qint16(level), samples.data() + 2 * i);
    }
    QByteArray header("RIFF");
    const auto put32 = [&](quint32 value) { char b[4]; qToLittleEndian(value, b); header.append(b, 4); };
    const auto put16 = [&](quint16 value) { char b[2]; qToLittleEndian(value, b); header.append(b, 2); };
    put32(36 + samples.size());
    header.append("WAVEfmt ");
    put32(16); put16(1); put16(1); put32(rate); put32(rate * 2); put16(2); put16(16);
    header.append("data");
    put32(samples.size());
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(header + samples) == header.size() + samples.size();
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir dir;
    CHECK(dir.isValid());
    const auto first = dir.filePath("first.wav"), second = dir.filePath("second.wav");
    CHECK(wave(first, 700) && wave(second, 900));
    const auto track = [](const QString &path) { return QVariantMap{{"external", path}, {"stream", 0}}; };
    auto &speech = SpeechEnergy::shared();
    QObject receiver;
    const auto wait = [&](auto done) {
        QElapsedTimer timer;
        timer.start();
        while (!done() && timer.elapsed() < 60000) QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
        return done();
    };

    // Both subtitle tracks asking at once share one FFmpeg pass and get the same frames.
    int answers = 0;
    QList<float> a, b;
    CHECK(speech.listen(first, track(first), 0, &receiver, [&](bool ok, const QList<float> &frames) { answers += ok; a = frames; }));
    CHECK(speech.listen(first, track(first), 0, &receiver, [&](bool ok, const QList<float> &frames) { answers += ok; b = frames; }));
    CHECK(speech.passes() == 1);
    CHECK(wait([&] { return answers == 2; }));
    CHECK(a.size() > 4000 && a == b);

    // The last result answers again without reading, and never during the call.
    bool cached = false;
    CHECK(speech.listen(first, track(first), 0, &receiver, [&](bool ok, const QList<float> &frames) { cached = ok && frames == a; }));
    CHECK(!cached);
    CHECK(wait([&] { return cached; }) && speech.passes() == 1);

    // A file replaced at the same path is read again once it has closed.
    CHECK(wave(first, 500, 160));
    speech.forget();
    bool fresh = false;
    CHECK(speech.listen(first, track(first), 0, &receiver, [&](bool ok, const QList<float> &frames) { fresh = ok && frames.size() > a.size(); }));
    CHECK(wait([&] { return fresh; }) && speech.passes() == 2);

    // One of two waiting can stop waiting, and the other still gets its answer.
    bool cancelled = false, kept = false;
    const auto gone = speech.listen(second, track(second), 0, &receiver, [&](bool, const QList<float> &) { cancelled = true; });
    CHECK(speech.listen(second, track(second), 0, &receiver, [&](bool ok, const QList<float> &) { kept = ok; }));
    speech.cancel(gone);
    CHECK(wait([&] { return kept; }) && !cancelled && speech.passes() == 3);

    // A pass nobody waits for any more stops, and answers nobody.
    bool answered = false;
    const auto third = dir.filePath("third.wav");
    CHECK(wave(third, 500));
    const auto alone = speech.listen(third, track(third), 0, &receiver, [&](bool, const QList<float> &) { answered = true; });
    speech.cancel(alone);
    QElapsedTimer pause;
    pause.start();
    while (pause.elapsed() < 3000) QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    CHECK(!answered && speech.passes() == 4);

    // A missing file answers that too little could be read.
    bool missing = false, missingOk = true;
    CHECK(speech.listen(dir.filePath("missing.wav"), track(dir.filePath("missing.wav")), 0, &receiver, [&](bool ok, const QList<float> &) {
        missing = true;
        missingOk = ok;
    }));
    CHECK(wait([&] { return missing; }) && !missingOk);
    // A track that isn't in a file isn't read.
    CHECK(!speech.listen({}, {}, 0, &receiver, [](bool, const QList<float> &) {}));
    return 0;
}
