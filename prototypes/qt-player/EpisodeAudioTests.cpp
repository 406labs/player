#include "EpisodeAudio.h"
#include <QTemporaryDir>
#include <QCoreApplication>
#include <QDataStream>
#include <QStandardPaths>
#include <QFile>
#include <QRandomGenerator>
#include <cmath>
using namespace EpisodeAudio;

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QRandomGenerator random(19);
    Words a,b;
    for (int i=0; i<850; ++i) { a << random.generate(); b << random.generate(); }
    for (int i=80; i<400; ++i) b[i+96] = a[i];
    if (match(a,b,false) != Span(10,50) || match(b,a,false) != Span(22,62)) return 1;
    if (match(a,a,false).second || match(Words(700,0),Words(700,0),false).second) return 2;
    for (int i=485; i<850; ++i) b[i] = a[i];
    if (match(a,b,true).second) return 3;
    for (int i=80; i<400; ++i) b[i+96] = random.generate();
    if (match(a,b,true).second != 850./8 || match(a,b,false).second) return 4;
    QTemporaryDir dir;
    if (!dir.isValid()) return 5;
    QFile data(dir.filePath("test.sig"));
    if (!data.open(QIODevice::WriteOnly) || data.write("data") != 4) return 6;
    data.close();
    if (trim(dir.path(),4) != 4 || trim(dir.path(),0) || data.exists()) return 7;
    QByteArray pcm(1024 * 500, Qt::Uninitialized);
    for (char &byte : pcm) byte = char(random.generate() & 255);
    auto result = fingerprint(pcm);
    if (result.size() != 500 || result[42] == result[43]) return 8;
    if (QStandardPaths::findExecutable("ffmpeg").isEmpty() || QStandardPaths::findExecutable("ffprobe").isEmpty()) {
        qInfo("Skipping decoded audio fixture. FFmpeg tools unavailable.");
        return 0;
    }
    const auto noise = [&](int seconds) {
        QByteArray bytes(8192 * seconds, Qt::Uninitialized);
        for (char &byte : bytes) byte = char(random.generate() & 255);
        return bytes;
    };
    const auto intro = noise(34), outro = noise(30);
    const QStringList files{"Series S01E01.wav", "Series S01E02.wav"};
    for (int i=0; i<2; ++i) {
        auto bytes = noise(120);
        bytes.replace((6 + i * 4) * 8192, intro.size(), intro);
        bytes.replace((78 + i * 2) * 8192, outro.size(), outro);
        QFile file(dir.filePath(files[i]));
        if (!file.open(QIODevice::WriteOnly)) return 9;
        QDataStream wave(&file);
        wave.setByteOrder(QDataStream::LittleEndian);
        wave.writeRawData("RIFF",4);
        wave << quint32(36 + bytes.size());
        wave.writeRawData("WAVEfmt ",8);
        wave << quint32(16) << quint16(1) << quint16(1) << quint32(4096) << quint32(8192) << quint16(2) << quint16(16);
        wave.writeRawData("data",4);
        wave << quint32(bytes.size());
        if (file.write(bytes) != bytes.size()) return 10;
    }
    std::atomic_uint generation{1};
    for (int i=0; i<2; ++i) {
        auto spans = analyze(dir.filePath(files[0]), 0, 120, files, dir.path(), generation, 1);
        if (std::abs(spans.opening.first-6) > .3 || std::abs(spans.opening.second-40) > .3 ||
            std::abs(spans.ending.first-78) > .3 || std::abs(spans.ending.second-108) > .3) {
            qWarning("Unexpected spans %.3f-%.3f and %.3f-%.3f", spans.opening.first, spans.opening.second,
                     spans.ending.first, spans.ending.second);
            return 11;
        }
        if (trim(dir.path(), 1000000) != 4*60*8*4) return 12;
    }
    if (analyze(dir.filePath(files[0]), 0, 120, files, dir.path(), generation, 0).opening.second) return 13;
    return 0;
}
