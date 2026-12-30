// The threads that make pictures for History and that look for segments wait for their own programs. One that takes its
// time to end, as on a drive that no longer answers, mustn't hold up the next file or quitting.
#include "SlowProcess.h"
#include "TestWait.h"
#include <QGuiApplication>
#include <QTemporaryDir>
#include <cstring>

#define CHECK(test) do { if (!(test)) { qCritical("Failure at %d: %s", __LINE__, #test); return 1; } } while (false)

#define MediaProcess SlowProcess
#include "History.cpp"
#include "EpisodeAudio.cpp"

namespace {
// What a card in History asks for.
class Card {
public:
    Card(HistoryStills &stills, const QString &file, int second) {
        const QString provider = "image://history/";
        response.reset(stills.requestImageResponse(HistoryStills::url(file, second).mid(provider.size()), {}));
        QObject::connect(response.get(), &QQuickImageResponse::finished, response.get(), [this] { finished = true; });
    }
    void leave() { response->cancel(); }
    // The picture, or a transparent pixel when there is none.
    QImage picture() {
        if (!waitUntil([this] { return finished; }, {})) return {};
        const std::unique_ptr<QQuickTextureFactory> texture(response->textureFactory());
        return texture->image();
    }
    bool isRed() {
        const auto image = picture();
        const auto middle = image.pixel(image.width() / 2, image.height() / 2);
        return image.width() > 1 && qRed(middle) > 200 && qGreen(middle) < 50;
    }
private:
    std::unique_ptr<QQuickImageResponse> response;
    bool finished = false;
};

int pictures(const QString &stuck, const QString &next) {
    HistoryStills stills;
    const int most = MediaExtraction::mostEndingPerFile;
    QList<std::shared_ptr<Card>> gone;
    for (int i = 1; i <= most; ++i) {
        gone.append(std::make_shared<Card>(stills, stuck, i));
        CHECK(waitUntil([&] { return SlowProcess::stuck() == i; }, {}));
        gone.last()->leave();
        CHECK(Card(stills, next, i).isRed() && SlowProcess::stuck() == i);
    }
    // There is no room for another one on this file. That isn't held against the file later.
    CHECK(Card(stills, stuck, 3).picture().width() == 1 && SlowProcess::stuck() == most);
    SlowProcess::letKilledEnd();
    CHECK(waitUntil([] { return !SlowProcess::stuck() && MediaExtraction::hasRoom({}) && MediaExtraction::ending.isEmpty(); }, {}));
    SlowProcess::stuckProgram.clear();
    CHECK(Card(stills, stuck, 3).isRed());
    SlowProcess::stuckProgram = "ffmpeg";

    // Quitting doesn't use up the 4 seconds a picture can take.
    Card last(stills, stuck, 4);
    CHECK(waitUntil([] { return SlowProcess::stuck() == 1; }, {}));
    QElapsedTimer clock;
    clock.start();
    stills.shutdown();
    CHECK(clock.elapsed() < 3500 && SlowProcess::stuck() == 1);
    return 0;
}

int segments(const QString &stuck) {
    const auto before = SlowProcess::stuck();
    std::atomic_uint generation{1};
    QThreadPool pool;
    pool.start([&] { EpisodeAudio::analyze(stuck, {1, 0, 1, {}}, 300, {}, {}, generation, 1); });
    CHECK(waitUntil([&] { return SlowProcess::stuck() == before + 1; }, {}));
    // Another file, or quitting.
    ++generation;
    CHECK(pool.waitForDone(patience * 1000) && SlowProcess::stuck() == before + 1);
    return 0;
}

int run() {
    QTemporaryDir directory;
    CHECK(directory.isValid());
    const auto stuck = directory.filePath("Stuck.mkv"), next = directory.filePath("Next.mkv");
    CHECK(QProcess::execute("ffmpeg", {"-nostdin", "-v", "error", "-f", "lavfi", "-i", "color=red:size=64x36:rate=5:duration=6",
        "-f", "lavfi", "-i", "sine=duration=6", "-c:v", "mpeg4", "-g", "1", "-c:a", "flac", next}) == 0 && QFile::copy(next, stuck));
    if (pictures(stuck, next) || segments(stuck)) return 1;
    // They have moved to this thread, which notices their end.
    SlowProcess::letKilledEnd();
    CHECK(waitUntil([] { return MediaExtraction::ending.isEmpty() && !SlowProcess::stuck(); }, {}));
    return 0;
}
}

int main(int argc, char **argv) {
    if (argc > 1 && !std::strcmp(argv[1], "stuck")) return beStuck();
    int result = 0;
    {
        // The pictures need one with a screen.
        qputenv("QT_QPA_PLATFORM", "offscreen");
        QGuiApplication app(argc, argv);
        result = run();
    }
    if (SlowProcess::awaited) {
        qCritical("Player waited for %d programs", SlowProcess::awaited.load());
        result = 1;
    }
    SlowProcess::letKilledEnd();
    return result;
}
#include "moc_History.cpp"
