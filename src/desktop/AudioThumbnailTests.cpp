#include "AudioThumbnail.h"
#include <QBuffer>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#ifdef Q_OS_WIN
#include "WindowsIntegration.h"
#include <QLibrary>
#include <qt_windows.h>
#include <shobjidl.h>
#include <shlwapi.h>
#include <thumbcache.h>
#include <wrl/client.h>
#endif

#define CHECK(test) do { if (!(test)) { qCritical() << __LINE__ << #test; return 1; } } while (false)

// Load the packaged entry points without registering anything on a test host.
static QImage shellPreview(const QString &helper, const QString &name) {
#ifdef Q_OS_WIN
    using Microsoft::WRL::ComPtr;
    QLibrary library(helper);
    auto getClass = reinterpret_cast<decltype(&DllGetClassObject)>(library.resolve("DllGetClassObject"));
    CLSID cls{};
    const auto id = QString::fromLatin1(WindowsIntegration::thumbnailClass).toStdWString();
    ComPtr<IClassFactory> factory;
    ComPtr<IInitializeWithStream> initializer;
    ComPtr<IThumbnailProvider> provider;
    ComPtr<IStream> stream;
    const auto path = QDir::toNativeSeparators(QFileInfo(name).absoluteFilePath()).toStdWString();
    if (!getClass || FAILED(CLSIDFromString(id.c_str(), &cls)) ||
        FAILED(getClass(cls, IID_PPV_ARGS(&factory))) ||
        FAILED(factory->CreateInstance(nullptr, IID_PPV_ARGS(&initializer))) ||
        FAILED(initializer.As(&provider)) ||
        FAILED(SHCreateStreamOnFileW(path.c_str(), STGM_READ | STGM_SHARE_DENY_WRITE, &stream)) ||
        FAILED(initializer->Initialize(stream.Get(), STGM_READ))) return {};
    HBITMAP bitmap = nullptr;
    WTS_ALPHATYPE alpha{};
    if (FAILED(provider->GetThumbnail(128, &bitmap, &alpha))) return {};
    auto image = QImage::fromHBITMAP(bitmap);
    DeleteObject(bitmap);
    return image;
#else
    const auto output = name + ".png";
    if (QProcess::execute(helper, {name, output, "128"}) != 0) return {};
    return QImage(output);
#endif
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    // The file manager's entry point, where there is one.
    const auto helper = app.arguments().value(1);
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
    CHECK(!helper.isEmpty());
#endif
    QTemporaryDir dir;
    const auto cwd = QDir::currentPath();
    CHECK(dir.isValid() && QDir::setCurrent(dir.path()));
    auto encode = [](QStringList args) {
        return QProcess::execute("ffmpeg", QStringList{"-nostdin", "-loglevel", "error"} + args) == 0;
    };
    auto read = [](const QString &name) {
        QFile file(name);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
    };
    auto preview = [&](const QString &name, int side = 128) {
        QBuffer input;
        input.setData(read(name));
        input.open(QIODevice::ReadOnly);
        return audioThumbnail(input, side);
    };
    // Both functions, which must agree on audio files.
    auto both = [&](const QString &name) {
        QBuffer input;
        input.setData(read(name));
        input.open(QIODevice::ReadOnly);
        const auto image = preview(name);
        return explorerThumbnail(input, 128) == image ? image : QImage{};
    };
    for (auto name : {"tone.mp3", "tone.wav", "tone.flac", "tone.m4a", "tone.ogg"}) {
        qInfo() << "Checking" << name;
        CHECK(encode({"-f", "lavfi", "-i", "sine=duration=0.35", name}));
        auto image = preview(name);
        CHECK(image.size() == QSize(128, 128) && image.pixelColor(0, 0).green() < 50);
        int tall = 0;
        for (int x = 0; x < 128; ++x) tall += image.pixelColor(x, 44).green() > 150;
        CHECK(tall > 32);
    }
    CHECK(encode({"-f", "lavfi", "-i", "anullsrc=duration=0.1", "quiet.mp3"}));
    auto quiet = preview("quiet.mp3");
    CHECK(!quiet.isNull());
    for (int x = 0; x < 128; ++x) CHECK(quiet.pixelColor(x, 44).green() < 50);
    CHECK(encode({"-i", "tone.mp3", "-f", "lavfi", "-i", "color=lime:size=200x100:duration=0.01",
                  "-map", "0:a", "-map", "1:v", "-c:a", "copy", "-c:v", "png", "-disposition:v", "attached_pic",
                  "-metadata:s:v", "comment=Cover (front)", "with cover.mp3"}));
    auto cover = preview("with cover.mp3");
    CHECK(cover.size() == QSize(128, 64) && cover.pixelColor(0, 0).green() > 230);
    for (const auto &name : {"tone.mp3", "with cover.mp3"}) {
        if (helper.isEmpty()) break;
        auto before = read(name);
        auto result = shellPreview(helper, name);
        auto expected = preview(name);
        CHECK(result.size() == expected.size() && result.pixelColor(0, 0) == expected.pixelColor(0, 0));
        CHECK(read(name) == before);
    }
    CHECK(preview("tone.mp3", 0).isNull() && preview("tone.mp3", 1025).isNull());
    CHECK(encode({"-f", "lavfi", "-i", "color=red:size=160x90:duration=0.1", "-i", "tone.mp3", "-c:v", "mpeg4", "movie.mp4"}));
    CHECK(preview("movie.mp4").isNull());
#ifdef Q_OS_WIN
    // Existing Windows defaults share one thumbnail handler for MP3s and movies.
    CHECK(encode({"-f", "lavfi", "-i", "color=red:size=120x90:duration=2", "-vf", "setsar=4/3", "-c:v", "mpeg4", "silent.mkv"}));
    for (auto name : {"movie.mp4", "silent.mkv"}) {
        const auto before = read(name);
        auto frame = shellPreview(helper, name);
        CHECK(frame.size() == QSize(128, 72) && frame.pixelColor(64, 36).red() > 230);
        CHECK(read(name) == before);
    }
#endif
    // Joined MP3s can change format on the way. Quiet and loud parts show that each is drawn where it belongs.
    auto part = [&](const QString &name, int rate, int channels, const char *level, const char *length) {
        return encode({"-f", "lavfi", "-i", QString("aevalsrc=%1*sin(2*PI*440*t):s=%2:d=%3").arg(level).arg(rate).arg(length),
                       "-ac", QString::number(channels), "-c:a", "libmp3lame", "-b:a", "64k", "-write_xing", "0", "-id3v2_version", "0", name});
    };
    CHECK(part("mono.mp3", 44100, 1, "0.02", "1") && part("stereo.mp3", 44100, 2, "0.8", "1") &&
          part("48 kHz.mp3", 48000, 2, "0.8", "1") && part("48 kHz mono.mp3", 48000, 1, "0.02", "1") &&
          part("short.mp3", 44100, 1, "0.02", "0.05") && part("quiet stereo.mp3", 44100, 2, "0.02", "1"));
    const auto loud = [](const QImage &image, int from, int to) {
        int tall = 0;
        for (int x = from; x < to; ++x) tall += image.pixelColor(x, 44).green() > 150;
        return tall > (to - from) / 4;
    };
    const auto level = [&](const QImage &image, int part, int parts) {
        // Leave out the bars next to a change, which can show either part.
        const int from = 12 + 104 * part / parts + 6, to = 12 + 104 * (part + 1) / parts - 6;
        return loud(image, from, to);
    };
    struct Join { const char *name; QStringList parts; QList<bool> loud; };
    for (const auto &join : {Join{"channels", {"mono", "stereo"}, {false, true}},
                             Join{"rate", {"quiet stereo", "48 kHz"}, {false, true}},
                             Join{"both", {"mono", "48 kHz"}, {false, true}},
                             Join{"several", {"mono", "stereo", "48 kHz mono", "48 kHz"}, {false, true, false, true}},
                             Join{"start", {"short", "48 kHz"}, {true}},
                             Join{"same", {"quiet stereo", "stereo"}, {false, true}}}) {
        qInfo() << "Checking joined" << join.name;
        QByteArray data;
        for (const auto &name : join.parts) data += read(name + ".mp3");
        QFile file("joined.mp3");
        CHECK(file.open(QIODevice::WriteOnly) && file.write(data) == data.size());
        file.close();
        const auto image = both("joined.mp3");
        CHECK(image.size() == QSize(128, 128));
        for (int i = 0; i < join.loud.size(); ++i) CHECK(level(image, i, int(join.loud.size())) == join.loud[i]);
    }

    // The limit is 35,389,440 pixels, just under 5949 squared.
    const auto isWaveform = [&](const QImage &image) {
        return image.size() == QSize(128, 128) && image.pixelColor(0, 0).green() < 50 && loud(image, 0, 128);
    };
    CHECK(encode({"-i", "stereo.mp3", "-c:a", "alac", "stereo.m4a"}));
    for (int side : {600, 5920, 6000}) {
        const auto picture = QString("%1.jpg").arg(side);
        CHECK(encode({"-f", "lavfi", "-i", QString("color=lime:size=%1x%1").arg(side), "-frames:v", "1", picture}));
        for (const QString type : {"mp3", "m4a"}) {
            qInfo() << "Checking a cover of" << side << type;
            const auto name = QString("%1.%2").arg(side).arg(type);
            CHECK(encode({"-i", "stereo." + type, "-i", picture, "-map", "0:a", "-map", "1:v", "-c", "copy",
                          "-disposition:v", "attached_pic", name}));
            const auto image = both(name);
            if (side == 6000) CHECK(isWaveform(image));
            else CHECK(image.size() == QSize(128, 128) && image.pixelColor(0, 0).green() > 230);
            if (side != 600) continue;
            // Blank out the cover, except for the marker that says it is a JPEG.
            auto data = read(name);
            const auto jpeg = read(picture);
            const auto at = data.indexOf(jpeg.first(100));
            CHECK(at > 0);
            data.replace(at + 2, jpeg.size() - 2, QByteArray(jpeg.size() - 2, 0));
            QFile damaged("damaged." + type);
            CHECK(damaged.open(QIODevice::WriteOnly) && damaged.write(data) == data.size());
            damaged.close();
            CHECK(isWaveform(both("damaged." + type)));
        }
    }
    QFile bad("bad.mp3");
    CHECK(bad.open(QIODevice::WriteOnly) && bad.write("broken") == 6);
    bad.close();
    CHECK(preview("bad.mp3").isNull());
    CHECK(QDir::setCurrent(cwd));
}
