#include "TVmaze.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QEventLoop>
#include <QFile>
#include <QImage>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>

#define CHECK(expr) do { if (!(expr)) { qCritical("Failed at line %d: %s", __LINE__, #expr); return 1; } } while (false)

namespace {
class Reply : public QNetworkReply {
    QByteArray bytes = R"([{"show":{"id":7,"name":"Safe Name"}}])";
public:
    Reply(QObject *parent, int status) : QNetworkReply(parent) {
        if (status != 200) bytes.clear();
        open(QIODevice::ReadOnly);
        QTimer::singleShot(0, this, [this, status] {
            setAttribute(QNetworkRequest::HttpStatusCodeAttribute, status);
            setFinished(true);
            emit finished();
        });
    }
    void abort() override {}
    qint64 bytesAvailable() const override { return bytes.size() + QNetworkReply::bytesAvailable(); }
    qint64 readData(char *data, qint64 maximum) override {
        if (bytes.isEmpty()) return -1;
        const auto n = qMin(maximum, qint64(bytes.size()));
        memcpy(data, bytes.constData(), n);
        bytes.remove(0, n);
        return n;
    }
};

class OfflineNetwork : public QNetworkAccessManager {
public:
    QList<QUrl> urls;
    QNetworkReply *createRequest(Operation, const QNetworkRequest &request, QIODevice *) override {
        urls << request.url();
        // TVmaze answers 404 when a show has no episode with that number.
        return new Reply(this, request.url().path().endsWith("/episodebynumber") ? 404 : 200);
    }
};
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    app.setOrganizationName("PlayerTests");
    app.setApplicationName("TVmaze");
    QTemporaryDir temp;
    CHECK(temp.isValid());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temp.path());
    const auto cache = temp.filePath("fixtures");
    CHECK(QDir().mkpath(cache));
    const auto seed = [&](QByteArray url, QByteArray data) {
        auto hash = QCryptographicHash::hash(url, QCryptographicHash::Sha256).toHex();
        QFile file(cache + "/" + QString::fromLatin1(hash) + ".body");
        return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
    };
    OfflineNetwork network;
    const QString path = "/private/Movies/Sample/Season 1/S01E01-E02.mkv";
    const QStringList files{"S01E01-E02.mkv", "S01E02.mkv", "S01E05.mkv", "A Pilot Again.mkv"};
    CHECK(TVmaze::parse(path)["name"] == "Sample");
    CHECK(TVmaze::parse("The.Series.02x04.Title.mp4")["suffix"] == "Title");
    CHECK(TVmaze::parse("S01E03abc.mkv").isEmpty());
    TVmaze service(cache, &network);
    CHECK(!service.enabled());
    service.request(path);
    service.search("Sample");
    service.prepareHints(path);
    service.prepareOrder(path);
    app.processEvents();
    CHECK(network.urls.isEmpty());
    CHECK(service.hints(path).isEmpty() && service.adjacent(path, files, 1) == 1);
    CHECK(service.later(path, files) == 3);

    const QByteArray show = R"({"name":"Sample","id":13,"genres":["Drama","Comedy"],"image":{"medium":"https://static.tvmaze.com/sample.jpg"},"summary":"<p>A &amp; B</p>","externals":{"imdb":"tt1234567"}})";
    CHECK(seed("https://api.tvmaze.com/search/shows?q=Sample", "[{\"show\":" + show + "}]"));
    CHECK(seed("https://api.tvmaze.com/shows/13/episodes?specials=1", R"([
        {"id":1,"season":1,"number":1,"name":"Starting","airdate":"2001-01-01","image":{"medium":"https://invalid.example/never.jpg"}},
        {"id":2,"season":1,"number":2,"name":"Following","airdate":"2001-01-02"},
        {"id":3,"season":1,"number":3,"name":"A Pilot Again","airdate":"2001-01-03"},
        {"id":4,"season":1,"number":4,"name":"Missing","airdate":"2001-01-04"},
        {"id":5,"season":1,"number":5,"name":"Unaired","airdate":"2999-01-01"},
        {"id":6,"season":2,"number":1,"name":"Other season","airdate":"2001-01-06"}
    ])"));
    CHECK(seed("https://api.tvmaze.com/shows/13/cast", R"([{"person":{"id":1,"name":"Actor","url":"file:///bad"},"character":{"name":"Role"}}])"));
    CHECK(seed("https://static.tvmaze.com/sample.jpg", "fixture"));
    for (const auto *option : {"posters", "episodeDetails", "stills", "details", "cast", "progress", "missing", "order", "hints"})
        service.setOption(option, true);
    service.request(path);
    service.prepareHints(path);
    const auto card = service.metadata(path, files, files.mid(0,1));
    CHECK(card["name"] == "Sample" && card["missing"] == "Missing S01E04");
    CHECK(card["progress"] == "Season 1 · 2 of 4 watched");
    CHECK(card["episodeTitle"] == "Starting" && card["summary"] == "A & B");
    CHECK(card["genres"] == "Drama, Comedy");
    CHECK(card["poster"].toString().startsWith("image://tvmaze/") && card["still"].toString().isEmpty());
    {
        TVmazeImages images(service.cacheDirectory());
        const auto id = card["poster"].toString().section('/', 3);
        const auto decoded = [&](QSize original, QSize shown) {
            QImage picture(original, QImage::Format_RGB32);
            picture.fill(Qt::red);
            if (!picture.save(cache + "/" + id, "JPG")) return QSize();
            QSize size;
            const auto result = images.requestImage(id, &size, shown).size();
            return size == original ? result : QSize();
        };
        // Tall and wide pictures both cover the size they're shown at, in their own shape.
        CHECK(decoded({2000, 3000}, {288, 512}) == QSize(342, 512));
        CHECK(decoded({2000, 3000}, {288, 384}) == QSize(288, 432));
        CHECK(decoded({1920, 1080}, {380, 512}) == QSize(911, 512));
        // Small ones stay as they are.
        CHECK(decoded({210, 295}, {288, 512}) == QSize(210, 295));
        CHECK(decoded({250, 140}, {380, 512}) == QSize(250, 140));
        CHECK(decoded({680, 1000}, {}) == QSize(680, 1000));
        QSize size;
        CHECK(images.requestImage("missing.body", &size, {288, 512}).isNull());
    }
    CHECK(card["cast"].toList().size() == 1);
    CHECK(card["cast"].toList().first().toMap()["url"].toString().isEmpty());
    CHECK(service.adjacent(path, files, 1) == 3 && service.adjacent(path, files, -1) == -1);
    // The pilot plays third in episode order, and S01E02 is already part of this file.
    CHECK(service.later(path, files) == 2);
    CHECK(service.hints(path)["imdb"] == "1234567");
    service.search("Sample");
    CHECK(service.results().size() == 1 && !service.searching());
    CHECK(seed("https://api.tvmaze.com/shows/14", R"({"id":14,"name":"Remake"})"));
    CHECK(seed("https://api.tvmaze.com/shows/14/cast", "[]"));
    CHECK(seed("https://api.tvmaze.com/shows/14/episodes?specials=1", "[]"));
    service.selection(path, 14);
    CHECK(service.metadata(path, {}, {})["name"] == "Remake");
    {
        TVmaze reloaded(cache, &network);
        reloaded.request(path);
        CHECK(reloaded.metadata(path, {}, {})["manual"].toBool());
    }
    service.selection(path, 0);
    CHECK(service.metadata(path, {}, {})["name"] == "Sample");
    const QString unnumbered = "/private/Movies/Sample/Season 1/A Pilot Again.mkv";
    service.request(unnumbered);
    CHECK(service.metadata(unnumbered, {}, {})["episodeTitle"] == "A Pilot Again");

    // One History card can alternate between unrelated files in the same folder.
    const QString first = "/private/Movies/First.mp4";
    const QString second = "/private/Movies/Second.mp4";
    CHECK(seed("https://api.tvmaze.com/search/shows?q=Movies", "[]"));
    CHECK(seed("https://api.tvmaze.com/shows/13", show));
    service.request(first);
    service.request(second);
    service.selection(first, 13);
    CHECK(service.metadata(first, {}, {})["poster"] == card["poster"]);
    CHECK(service.metadata(second, {}, {}).isEmpty());

    // A bare episode tag still uses the folder's series match, the old key for loose files.
    service.selection("/private/Movies/S01E01.mkv", 14);
    const QString episode = "/private/Movies/S01E02.mkv";
    service.request(episode);
    CHECK(service.metadata(episode, {}, {})["name"] == "Remake");
    CHECK(service.metadata(second, {}, {}).isEmpty());

    service.selection(second, 14);
    {
        TVmaze reloaded(cache, &network);
        reloaded.request(first);
        reloaded.request(second);
        CHECK(reloaded.metadata(first, {}, {})["name"] == "Sample");
        CHECK(reloaded.metadata(second, {}, {})["name"] == "Remake");
        reloaded.selection(second, 0);
        CHECK(reloaded.metadata(second, {}, {}).isEmpty());
        CHECK(reloaded.metadata(first, {}, {})["name"] == "Sample");
    }

    service.disable();
    service.setOption("details", true);
    service.setOption("aliases", true);
    CHECK(seed("https://api.tvmaze.com/search/shows?q=Alias", "[{\"show\":" + show + "}]"));
    CHECK(seed("https://api.tvmaze.com/shows/13/akas", R"([{"name":"Álias"}])"));
    const QString alias = "/private/Movies/Alias.S01E02.mkv";
    service.request(alias);
    CHECK(service.metadata(alias, {}, {})["name"] == "Sample");
    app.processEvents();
    CHECK(network.urls.isEmpty());
    // Two shows share a name and only one has this episode. The other answers 404.
    CHECK(seed("https://api.tvmaze.com/search/shows?q=Twins",
               R"([{"show":{"id":21,"name":"Twins"}},{"show":{"id":22,"name":"Twins"}}])"));
    CHECK(seed("https://api.tvmaze.com/shows/21/episodebynumber?season=3&number=4", R"({"id":9,"season":3,"number":4})"));
    const QString twins = "/private/Movies/Twins S03/Twins S03E04.mkv";
    service.request(twins);
    CHECK(service.metadata(twins, {}, {}).isEmpty());
    {
        QEventLoop waiting;
        QObject::connect(&service, &TVmaze::changed, &waiting, &QEventLoop::quit);
        QTimer::singleShot(3000, &waiting, &QEventLoop::quit);
        waiting.exec();
    }
    CHECK(network.urls.size() == 1 && network.urls.first().path() == "/shows/22/episodebynumber");
    CHECK(service.metadata(twins, {}, {})["id"] == 21);
    network.urls.clear();
    {
        // The next launch reuses the saved miss, so the card loads without waiting for TVmaze.
        TVmaze relaunched(cache, &network);
        relaunched.request(twins);
        CHECK(relaunched.metadata(twins, {}, {})["id"] == 21);
        app.processEvents();
        CHECK(network.urls.isEmpty());
    }
    {
        // After a day the saved miss still answers at once, and is checked again in the background.
        auto hash = QCryptographicHash::hash("https://api.tvmaze.com/shows/22/episodebynumber?season=3&number=4", QCryptographicHash::Sha256).toHex();
        QFile miss(cache + "/" + QString::fromLatin1(hash) + ".body");
        CHECK(miss.open(QIODevice::ReadWrite) && miss.readAll() == "[]");
        CHECK(miss.setFileTime(QDateTime::currentDateTimeUtc().addDays(-2), QFile::FileModificationTime));
        miss.close();
        TVmaze later(cache, &network);
        later.request(twins);
        CHECK(later.metadata(twins, {}, {})["id"] == 21);
        QEventLoop waiting;
        QObject::connect(&later, &TVmaze::changed, &waiting, &QEventLoop::quit);
        QTimer::singleShot(3000, &waiting, &QEventLoop::quit);
        waiting.exec();
        CHECK(network.urls.size() == 1 && network.urls.first().path() == "/shows/22/episodebynumber");
        CHECK(later.metadata(twins, {}, {})["id"] == 21);
        network.urls.clear();
    }
    const QString secret = "/private/Movies/Safe.Name.S02E03.private.mkv";
    service.request(secret);
    service.request(secret);
    service.search("Safe Name");
    CHECK(service.searching());
    QObject::connect(&service, &TVmaze::changed, &app, &QCoreApplication::quit);
    QTimer::singleShot(3000, &app, &QCoreApplication::quit);
    app.exec();
    CHECK(network.urls.size() == 1);
    CHECK(network.urls.first().toEncoded() == "https://api.tvmaze.com/search/shows?q=Safe%20Name");
    CHECK(service.metadata(secret, {}, {})["name"] == "Safe Name");
    CHECK(service.results().size() == 1 && !service.searching());
    service.disable();
    CHECK(service.metadata(secret, {}, {}).isEmpty());
    service.clearCache(true);
    CHECK(QDir(cache).entryList(QDir::Files).isEmpty());
    return 0;
}
