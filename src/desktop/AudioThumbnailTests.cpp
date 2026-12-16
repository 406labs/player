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
    CHECK(app.arguments().size() == 2);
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
        auto before = read(name);
        auto result = shellPreview(app.arguments()[1], name);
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
        auto frame = shellPreview(app.arguments()[1], name);
        CHECK(frame.size() == QSize(128, 72) && frame.pixelColor(64, 36).red() > 230);
        CHECK(read(name) == before);
    }
#endif
    QFile bad("bad.mp3");
    CHECK(bad.open(QIODevice::WriteOnly) && bad.write("broken") == 6);
    bad.close();
    CHECK(preview("bad.mp3").isNull());
    CHECK(QDir::setCurrent(cwd));
}
