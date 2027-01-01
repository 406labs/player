#include "OtherPrograms.h"
#include "SubdlClient.h"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QStringEncoder>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>
#include <functional>

#define CHECK(expr) do { if (!(expr)) { qCritical("Failed at line %d: %s", __LINE__, #expr); return false; } } while (false)

namespace {
const QByteArray srt = "1\r\n00:00:01,000 --> 00:00:02,000\r\nHello\r\n\r\n";
const QString key = "test-key-0123456789";

QJsonObject json(const QByteArray &text) { return QJsonDocument::fromJson(text).object(); }

bool write(const QString &path, const QByteArray &data) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

bool addresses() {
    const Subdl::Endpoints subdl;
    for (const auto *good : {"https://dl.subdl.com/subtitle/a/b", "https://api.subdl.com/x", "https://cdn.subdl.com/x", "https://subdl.com/x"})
        CHECK(subdl.trusts(QUrl(good)));
    for (const auto *bad : {"http://dl.subdl.com/x", "https://dl.subdl.com.evil.test/x", "https://evilsubdl.com/x", "https://dl.subdl.com:8443/x",
                            "https://user@dl.subdl.com/x", "https://user:pass@dl.subdl.com/x", "ftp://dl.subdl.com/x", "file:///etc/passwd", "https://127.0.0.1/x", ""})
        CHECK(!subdl.trusts(QUrl(bad)) && !subdl.takesKey(QUrl(bad)));
    CHECK(subdl.takesKey(QUrl("https://dl.subdl.com/x")) && !subdl.takesKey(QUrl("https://cdn.subdl.com/x")) && !subdl.takesKey(QUrl("https://subdl.com/x")));
    CHECK(subdl.file("/subtitle/abc/def") == QUrl("https://dl.subdl.com/subtitle/abc/def"));
    CHECK(subdl.file("https://dl.subdl.com/subtitle/abc/def?api_key=secret") == QUrl("https://dl.subdl.com/subtitle/abc/def"));
    CHECK(subdl.file("/subtitle/abc/def?api_key=secret&v=2") == QUrl("https://dl.subdl.com/subtitle/abc/def?v=2"));
    for (const auto *bad : {"//evil.test/x", "https://evil.test/x", "http://dl.subdl.com/x", "javascript:alert(1)", ""})
        CHECK(!subdl.file(bad).isValid());
    CHECK(SubdlClient::validKey(key) && !SubdlClient::validKey("") && !SubdlClient::validKey("two words") &&
          !SubdlClient::validKey("line\r\nInjected: 1") && !SubdlClient::validKey(QString(1025, 'a')) && !SubdlClient::validKey("clé"));
    return true;
}

bool queries() {
    const auto file = Subdl::searchFile("Suits.S03E06.1080p & more.mkv", "es");
    CHECK(file.path() == "/api/v2/files/search" && file.season == 3 && file.episode == 6);
    CHECK(file.query(1) == "filename=Suits.S03E06.1080p%20%26%20more.mkv&engine=local&unpack=1&languages=es&subs_per_page=30");
    CHECK(file.query(2).contains("&page=2&"));
    CHECK(Subdl::searchFile("Suits 3x06.mkv", "en").episode == 6);
    CHECK(Subdl::searchFile("Film.1920x1080.mkv", "en").episode == -1);
    const auto movie = Subdl::searchTitle(" Dune: Part Two ", "pt-br", {});
    CHECK(movie.path() == "/api/v2/subtitles/search");
    CHECK(movie.query(1) == "film_name=Dune%3A%20Part%20Two&languages=br_pt&subs_per_page=30");
    CHECK(Subdl::searchTitle("  ", "en", {}).query(1).isEmpty());
    const QVariantMap hints{{"name", "La Casa de Papel"}, {"sourceTitle", "Money Heist"}, {"imdb", "0068469"}, {"alternateTitles", QStringList{"Haus des Geldes"}}};
    for (const auto *title : {"Money Heist S02E03", "money.heist.2x03", "La casa de papel - 2x03", "Haus des Geldes s02e03"}) {
        const auto search = Subdl::searchTitle(title, "en", hints);
        CHECK(search.imdb == 68469 && search.title == "La Casa de Papel");
        CHECK(search.query(2) == "imdb_id=tt0068469&type=tv&season=2&episode=3&page=2&languages=en&subs_per_page=30");
    }
    // Editing the title drops the hints for the previous series.
    CHECK(Subdl::searchTitle("Dark S01E02", "zh-tw", hints).query(1) ==
          "film_name=Dark&type=tv&season=1&episode=2&languages=zh_bg&subs_per_page=30");
    CHECK(Subdl::languageCode("pt-pt") == "pt" && Subdl::languageCode("zh-cn") == "zh" && Subdl::languageCode("ja") == "ja");
    return true;
}

bool lists() {
    const auto episode = Subdl::searchFile("Show.S01E02.WEB-GRP.mkv", "es");
    const auto page = Subdl::results(episode, json(R"({"status":true,
        "totalPages":3,"currentPage":3,"match":{"title":"Show","season":1,"episode":2,"confidence":"high"},
        "subtitles":[
          {"n_id":"low","release_name":"Show.S01E02.HDTV","match_score":0.4,"hi":true,"unpack_files":[{"file_n_id":"f","name":"a.srt","season":0,"episode":0,"hi":false,"url":"/subtitle/low/f"}]},
          {"n_id":"Best","release_name":"Show.S01E02.WEB-GRP","match_score":0.93,"unpack_files":[{"file_n_id":"f","name":"a.srt","url":"/subtitle/Best/f"}]},
          {"n_id":"pack","release_name":"Show.S01","match_score":0.8,"full_season":true,"season":1,"unpack_files":[
            {"file_n_id":"e1","name":"Show.S01E01.srt","season":1,"episode":1,"url":"/subtitle/pack/e1"},
            {"file_n_id":"e2","name":"Show.S01E02.srt","season":0,"episode":2,"hi":true,"url":"/subtitle/pack/e2"},
            {"file_n_id":"n2","name":"..\u202e/Show 1x02\n.ass","season":null,"episode":null,"format":"ass","url":"/subtitle/pack/n2"},
            {"file_n_id":"txt","name":"Show.S01E02.txt","season":1,"episode":2,"format":"txt","url":"/subtitle/pack/txt"}]},
          {"n_id":"range","release_name":"Show 1-5","match_score":0.5,"episode_from":1,"episode_end":5,"unpack_files":[{"file_n_id":"z","name":"Show.S01E05.srt","season":1,"episode":5,"url":"/z"}]},
          {"n_id":"other-range","episode_from":3,"episode_end":5,"unpack_files":[{"file_n_id":"x","name":"x.srt","url":"/x"}]},
          {"n_id":"other-episode","season":1,"episode":3,"match_score":1,"unpack_files":[{"file_n_id":"f","name":"a.srt","url":"/subtitle/o/f"}]},
          {"n_id":"other-season","season":2,"episode":2,"match_score":1,"unpack_files":[{"file_n_id":"f","name":"a.srt","url":"/subtitle/o/f"}]},
          {"n_id":"../../escape","match_score":1,"unpack_files":[{"file_n_id":"f","name":"a.srt","url":"/subtitle/o/f"}]},
          {"n_id":"unlisted","release_name":"Show.S01E02.smi","match_score":1}]})"), {});
    CHECK(page && page->title == "Show" && !page->more && !page->guess);
    QStringList ids;
    for (const auto &row : page->rows) ids << row.toMap()["id"].toString();
    CHECK((ids == QStringList{"Best-f", "pack-e2", "pack-n2", "low-f"}));
    const auto best = page->rows[0].toMap(), named = page->rows[2].toMap(), low = page->rows[3].toMap();
    CHECK(best["match"].toBool() && best["link"] == "/subtitle/Best/f" && best["language"] == "es");
    CHECK(page->rows[1].toMap()["match"].toBool() && page->rows[1].toMap()["hearing"].toBool() && !named["hearing"].toBool() && page->rows[1].toMap()["link"] == "/subtitle/pack/e2");
    CHECK(!named["name"].toString().contains('\n') && !named["name"].toString().contains(QChar(0x202e)));
    CHECK(!low["match"].toBool() && low["hearing"].toBool());

    // SubDL recognizes absolute anime numbers that Player doesn't.
    const auto anime = Subdl::results(Subdl::searchFile("[Group] Show - 27.mkv", "en"), json(R"({"match":{"title":"Show","season":2,"episode":3},
        "subtitles":[{"n_id":"p","full_season":true,"season":2,"unpack_files":[
          {"file_n_id":"a","name":"02.srt","season":2,"episode":2,"url":"/a"},{"file_n_id":"b","name":"03.srt","season":2,"episode":3,"url":"/b"}]}]})"), {});
    CHECK(anime && anime->rows.size() == 1 && anime->rows[0].toMap()["id"] == "p-b");

    // An absolute number names no season, and a file from a later one can carry its own number too.
    const auto absolute = Subdl::results(Subdl::searchFile("[Group] Show - 07.mkv", "en"), json(R"({"totalPages":2,"currentPage":1,
        "match":{"title":"Show","season":null,"episode":null,"absolute_episode":7,"confidence":"low"},"subtitles":[
          {"n_id":"third","season":3,"episode":7,"match_score":0.6,"unpack_files":[{"file_n_id":"f","name":"Show.S03E07.ass","season":3,"episode":7,"url":"/f"}]},
          {"n_id":"one","season":0,"episode":7,"episode_from":7,"episode_end":7,"unpack_files":[{"file_n_id":"f","name":"Show.-.07.ass","season":0,"episode":0,"url":"/f"}]},
          {"n_id":"late","season":1,"episode":7,"episode_from":7,"episode_end":35,"unpack_files":[{"file_n_id":"f","name":"Show.S01E35.ass","season":1,"episode":35,"url":"/f"}]},
          {"n_id":"six","season":1,"episode":6,"unpack_files":[{"file_n_id":"f","name":"Show.S01E06.ass","season":1,"episode":6,"url":"/f"}]},
          {"n_id":"pack","season":1,"full_season":true,"unpack_files":[{"file_n_id":"f","name":"Show.S01E07.ass","season":1,"episode":7,"url":"/f"},
            {"file_n_id":"g","name":"Show.S01E08.ass","season":1,"episode":8,"url":"/g"}]}]})"), {});
    CHECK(absolute && absolute->rows.size() == 3 && absolute->rows[2].toMap()["id"] == "third-f" && absolute->rows[0].toMap()["id"] == "one-f" && absolute->rows[1].toMap()["id"] == "pack-f");
    CHECK(absolute->guess && absolute->more);

    // Every version in a movie's archive is offered, and pages never repeat a row.
    const auto movie = Subdl::searchTitle("Film", "en", {});
    const auto archive = json(R"({"results":[{"name":"The Film"}],"subtitles":[{"n_id":"m","release_name":"Film","unpack_files":[
        {"file_n_id":"1","name":"cd1.srt","url":"/subtitle/m/1"},{"file_n_id":"2","name":"cd2.srt","url":"/subtitle/m/2"}]}]})");
    const auto first = Subdl::results(movie, archive, {});
    CHECK(first && first->rows.size() == 2 && first->title == "The Film" && !first->more);
    CHECK(Subdl::results(movie, archive, first->rows)->rows.size() == 2);
    CHECK(Subdl::results(movie, json(R"({"subtitles":[],"totalPages":2,"currentPage":1})"), {})->more);
    CHECK(!Subdl::results(movie, json(R"({"subtitles":[],"totalPages":0,"currentPage":1})"), {})->more);
    CHECK(!Subdl::results(movie, json(R"({"status":true})"), {}));
    CHECK(Subdl::results(movie, json(R"({"subtitles":[null,3,"x",{}]})"), {})->rows.isEmpty());
    return true;
}

bool quotas() {
    const auto now = QDateTime::fromString("2026-12-26T20:00:00Z", Qt::ISODate);
    const auto midnight = QDateTime::fromString("2026-12-27T00:00:00Z", Qt::ISODate);
    for (const auto &value : {QString("14400"), QString::number(midnight.toSecsSinceEpoch()), QString::number(midnight.toMSecsSinceEpoch()), QString("2026-12-27T00:00:00.000Z")})
        CHECK(Subdl::resetTime(value, now) == midnight);
    for (const auto *bad : {"", "0", "-5", "soon", "2020-01-01T00:00:00Z", "999999999"}) CHECK(!Subdl::resetTime(bad, now).isValid());
    const auto quota = Subdl::accountQuota(json(R"({"usage":{"downloads":{"used":3,"limit":50,"remaining":47,"reset_at":"2026-12-27T00:00:00Z"}}})"), now);
    CHECK(quota.known() && quota.limit == 50 && quota.remaining == 47 && quota.reset == midnight);
    CHECK(!Subdl::accountQuota({}, now).known());

    using Problem = SubdlClient::Problem;
    SubdlClient::Result spent{Problem::Quota, 429, {}, {50, 0, midnight}};
    CHECK(SubdlClient::explain(spent, SubdlClient::Downloading, now).contains("downloads") &&
          SubdlClient::explain(spent, SubdlClient::Downloading, now).contains(SubdlClient::moment(midnight, now)));
    spent.quota.reset = {};
    CHECK(SubdlClient::explain(spent, SubdlClient::Searching, now) == "You’ve used all of today’s SubDL searches. Try again tomorrow.");
    for (auto problem : {Problem::Offline, Problem::Key, Problem::Plan, Problem::Hurry, Problem::Missing, Problem::Down, Problem::Refused, Problem::Redirect, Problem::Size, Problem::Reply})
        CHECK(!SubdlClient::explain({problem, 500, {}, {}}, SubdlClient::Searching, now).isEmpty());
    return true;
}

bool files() {
    const auto suffix = [](const QByteArray &data) { const auto read = Subdl::readSubtitle(data); return read ? read->suffix : QString(); };
    CHECK(suffix(srt) == "srt" && suffix("\xef\xbb\xbf" + srt) == "srt");
    CHECK(suffix("1\n00:00:01,000 --> 00:00:02,000\ncaf\xe9 \x93hi\x94\n") == "srt");
    CHECK(suffix("WEBVTT\n\n00:01.000 --> 00:02.000\nHello\n") == "vtt");
    CHECK(suffix("[Script Info]\r\n[V4+ Styles]\r\n[Events]\r\nFormat: x\r\nDialogue: 0,0:00:01.00,0:00:02.00,Default,,0,0,0,,Hi\r\n") == "ass");
    CHECK(suffix("[V4 Styles]\n[Events]\nDialogue: Marked=0,0:00:01.00,0:00:02.00,Default,,0,0,0,,Hi\n") == "ssa");
    CHECK(suffix("{1}{1}23.976\n{24}{48}Hello\n") == "sub");
    for (auto encoding : {QStringConverter::Utf16LE, QStringConverter::Utf16BE, QStringConverter::Utf32LE}) {
        QStringEncoder encoder(encoding, QStringConverter::Flag::WriteBom);
        const QByteArray bytes = encoder(QString("1\n00:00:01,000 --> 00:00:02,000\nمرحبا ñ\n"));
        const auto read = Subdl::readSubtitle(bytes);
        CHECK(read && read->suffix == "srt" && QString::fromUtf8(read->data).contains("مرحبا ñ"));
    }
    for (const auto &bad : {QByteArray(), QByteArray("<html>Sign in</html>"), QByteArray("PK\x03\x04zip"), QByteArray("1\n00:00:01,000 --> 00:00:02,000\n\n"),
                            srt + QByteArray(1, '\0'), srt + QByteArray(Subdl::MaxBytes, 'a'), QByteArray("{\"error\":\"x\"}")})
        CHECK(!Subdl::readSubtitle(bad));

    QTemporaryDir temp;
    CHECK(temp.isValid());
    const auto cache = temp.filePath("Subtitles");
    const Subdl::Subtitle subtitle{srt, "srt"}, styled{"[Events]\nDialogue: 0,0:00:01.00,0:00:02.00,D,,0,0,0,,Hi\n", "ass"};
    QString path;
    CHECK(!Subdl::readCache(cache, "abc", &path));
    CHECK(Subdl::saveCache(cache, "abc", subtitle) == QDir(cache).filePath("subdl-abc.srt"));
    CHECK(Subdl::readCache(cache, "abc", &path)->data == srt && path.endsWith("subdl-abc.srt"));
    // Identifiers that differ only in case stay apart on every disk.
    CHECK(!Subdl::readCache(cache, "ABC", &path) && !Subdl::saveCache(cache, "ABC", styled).isEmpty());
    CHECK(Subdl::readCache(cache, "ABC", &path)->suffix == "ass" && Subdl::readCache(cache, "abc", &path)->suffix == "srt");
    for (const auto *bad : {"../abc", "a/b", "", "a b", "a\\b"}) CHECK(Subdl::saveCache(cache, bad, subtitle).isEmpty());
    CHECK(Subdl::saveCache(cache, "abc", {srt, "exe"}).isEmpty());
    // A damaged cached copy is downloaded again.
    CHECK(write(QDir(cache).filePath("subdl-abc.srt"), "damaged") && !Subdl::readCache(cache, "abc", &path));
    {
        // Another program has it open for a moment.
        OpenElsewhere other(QDir(cache).filePath("subdl-abc.srt"), 300);
        CHECK(other && !Subdl::saveCache(cache, "abc", subtitle).isEmpty() && Subdl::readCache(cache, "abc", &path)->data == srt);
    }
    // A download from OpenSubtitles stays untouched and never answers for SubDL.
    const auto old = QDir(cache).filePath("opensubtitles-42.srt");
    CHECK(write(old, srt) && !Subdl::readCache(cache, "42", &path) && QFile::exists(old));

    const auto media = temp.filePath("Movie.mkv");
    CHECK(write(media, "video"));
    const auto saved = Subdl::saveBeside(media, "es", "abc", subtitle);
    CHECK(saved == temp.filePath("Movie.es.subdl-abc.srt") && Subdl::saveBeside(media, "es", "abc", subtitle) == saved);
    CHECK(Subdl::saveBeside(media, "es", "abc", {srt + "\n", "srt"}) == temp.filePath("Movie.es.subdl-abc-2.srt"));
    CHECK(Subdl::saveBeside(media, "../e", "abc", styled) == temp.filePath("Movie.e.subdl-abc.ass"));
    CHECK(Subdl::saveBeside(media, "es", "../abc", subtitle).isEmpty() && Subdl::saveBeside(temp.filePath("None.mkv"), "es", "abc", subtitle).isEmpty());
#ifndef Q_OS_WIN
    const auto target = temp.filePath("target");
    CHECK(QFile::link(target, temp.filePath("Movie.es.subdl-link.srt")));
    CHECK(Subdl::saveBeside(media, "es", "link", subtitle).endsWith("subdl-link-2.srt") && !QFile::exists(target));
    CHECK(QFile::link(target, QDir(cache).filePath("subdl-link.srt")) && Subdl::saveCache(cache, "link", subtitle).isEmpty() && !QFile::exists(target));
#endif
    return true;
}

// Stands in for SubDL on this computer, so no test ever contacts the real one.
class Server : public QTcpServer {
public:
    QList<QByteArray> requests;
    QByteArray reply;
    bool stall = false;
    // Answers each request by its target instead of with `reply`.
    std::function<void(const QByteArray &)> route;
    Server() {
        connect(this, &QTcpServer::newConnection, this, [this] {
            while (auto *socket = nextPendingConnection()) {
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
                    const auto request = socket->property("request").toByteArray() + socket->readAll();
                    socket->setProperty("request", request);
                    if (!request.endsWith("\r\n\r\n")) return;
                    requests << request;
                    if (route) route(request.split(' ').value(1));
                    socket->write(reply);
                    if (!stall) socket->disconnectFromHost();
                });
            }
        });
    }
    void answer(int code, const QByteArray &body, const QByteArray &headers = {}) {
        reply = "HTTP/1.1 " + QByteArray::number(code) + " Test\r\nContent-Length: " + QByteArray::number(body.size()) +
            "\r\nConnection: close\r\n" + headers + "\r\n" + body;
    }
};

QtMessageHandler previousHandler;
QByteArray logged;
void record(QtMsgType type, const QMessageLogContext &context, const QString &message) {
    logged += message.toUtf8() + '\n';
    previousHandler(type, context, message);
}

bool requests() {
    using Problem = SubdlClient::Problem;
    Server server;
    CHECK(server.listen(QHostAddress::LocalHost));
    const QUrl local("http://127.0.0.1:" + QString::number(server.serverPort()));
    QNetworkAccessManager network;
    SubdlClient client(&network, "1.2.3", nullptr, {local, local});
    const auto wait = [](const auto &start) {
        QEventLoop loop;
        SubdlClient::Result result;
        bool answered = false;
        start([&](const SubdlClient::Result &value) { result = value; answered = true; loop.quit(); });
        QTimer::singleShot(10'000, &loop, &QEventLoop::quit);
        if (!answered) loop.exec();
        return result;
    };
    const auto account = [&] { return wait([&](auto done) { client.account(key, done); }); };
    const auto find = [&] { return wait([&](auto done) { client.search(key, Subdl::searchFile("Film.mkv", "en"), 1, done); }); };
    const auto fetch = [&](const QVariantMap &file) { return wait([&](auto done) { client.download(key, file, done); }); };
    const QVariantMap row{{"id", "abc-f"}, {"link", "/subtitle/abc/f?api_key=" + key}};

    server.answer(200, R"({"usage":{"downloads":{"limit":50,"remaining":47}}})");
    auto result = account();
    CHECK(result.ok() && Subdl::accountQuota(json(result.data), QDateTime::currentDateTime()).remaining == 47);
    const auto sent = server.requests.last();
    CHECK(sent.startsWith("GET /api/v2/me HTTP/1.1\r\n") && sent.toLower().contains("\r\nauthorization: bearer " + key.toLatin1() + "\r\n") &&
          sent.toLower().contains("\r\nuser-agent: player v1.2.3\r\n") && !sent.toLower().contains("cookie"));

    server.answer(200, R"({"subtitles":[]})", "X-RateLimit-Limit: 2000\r\nX-RateLimit-Remaining: 1999\r\nX-RateLimit-Reset: 2099-01-01T00:00:00.000Z\r\n");
    result = find();
    CHECK(result.ok() && result.quota.limit == 2000 && result.quota.remaining == 1999 && result.quota.reset.isValid());
    CHECK(server.requests.last().startsWith("GET /api/v2/files/search?filename=Film.mkv&engine=local&unpack=1&languages=en&subs_per_page=30 HTTP"));

    server.answer(200, srt);
    CHECK(fetch(row).data == srt && server.requests.last().startsWith("GET /subtitle/abc/f HTTP"));
    for (const auto &request : std::as_const(server.requests)) CHECK(!request.left(request.indexOf("\r\n")).contains(key.toLatin1()));

    const struct { int code; const char *body; Problem problem; } errors[] = {
        {401, R"({"error":{"code":"unauthorized","message":"Not Authorized"}})", Problem::Key},
        {403, R"({"error":{"code":"forbidden","message":"test-key-0123456789"}})", Problem::Key},
        {403, "<html>Blocked</html>", Problem::Refused},
        {402, R"({"error":{"code":"pro_required"}})", Problem::Plan},
        {429, R"({"error":{"code":"quota_exceeded"}})", Problem::Quota},
        {403, R"({"status":false,"error":"quota_exceeded"})", Problem::Quota},
        {429, R"({"error":{"code":"rate_limited"}})", Problem::Hurry},
        {404, R"({"status":false,"error":"subtitle_not_found"})", Problem::Missing},
        {409, R"({"status":false,"error":"not_a_single_file"})", Problem::Refused},
        {400, "{}", Problem::Refused}, {500, "", Problem::Down}, {503, "<html>", Problem::Down}};
    for (const auto &error : errors) {
        server.answer(error.code, error.body);
        result = fetch(row);
        CHECK(result.problem == error.problem && result.code == error.code);
        const auto message = SubdlClient::explain(result, SubdlClient::Downloading);
        CHECK(!message.isEmpty() && !message.contains(key));
    }
    server.answer(429, "", "X-RateLimit-Remaining: 0\r\nX-RateLimit-Reset: 7200\r\n");
    CHECK(fetch(row).problem == Problem::Quota);
    server.answer(200, "<html>Welcome to the hotel</html>");
    CHECK(find().problem == Problem::Reply);

    // A redirect is refused without asking the new address, even one on the same host.
    const auto before = server.requests.size();
    for (const auto *target : {"https://evil.test/x", "/elsewhere"}) {
        server.answer(302, "", QByteArray("Location: ") + target + "\r\n");
        CHECK(fetch(row).problem == Problem::Redirect);
    }
    CHECK(server.requests.size() == before + 2);
    CHECK(fetch({{"id", "a"}, {"link", "https://evil.test/x"}}).problem == Problem::Redirect && server.requests.size() == before + 2);
    CHECK(wait([&](auto done) { client.account("bad\r\nkey", done); }).problem == Problem::Key && server.requests.size() == before + 2);

    server.answer(200, QByteArray(Subdl::MaxBytes + 1000, 'a'));
    CHECK(fetch(row).problem == Problem::Size);
    // A reply that stops halfway, and one that never ends.
    server.answer(200, srt);
    server.reply.chop(10);
    CHECK(fetch(row).problem == Problem::Offline);
    server.stall = true;
    client.deadline = 300;
    CHECK(fetch(row).problem == Problem::Offline);
    // A cancelled request never reports back.
    bool called = false;
    SubdlClient::cancel(client.download(key, row, [&called](const auto &) { called = true; }));
    QEventLoop pause;
    QTimer::singleShot(500, &pause, &QEventLoop::quit);
    pause.exec();
    CHECK(!called);
    server.close();
    CHECK(account().problem == Problem::Offline);
    return true;
}

// Behaves as SubDL did when tested with a real key, with invented shows:
// files are only listed on request, links carry the key, a pack's files can lack a season,
// anime has one number for all seasons, and downloading a whole subtitle counts even when it fails.
bool conversation() {
    Server server;
    CHECK(server.listen(QHostAddress::LocalHost));
    const QUrl local("http://127.0.0.1:" + QString::number(server.serverPort()));
    QNetworkAccessManager network;
    SubdlClient client(&network, "1.2.3", nullptr, {local, local});
    int used = 0;
    const auto listed = [](const QString &id, int season, int episode, const QString &name) {
        return QJsonObject{{"file_n_id", id}, {"name", name}, {"season", season}, {"episode", episode}, {"format", name.section('.', -1)}, {"hi", false}};
    };
    const auto subtitle = [](const QString &id, const QString &release, QJsonArray files, double score, QJsonObject more = {}) {
        for (auto file : files) {
            auto object = file.toObject();
            object["url"] = "/subtitle/" + id + "/" + object["file_n_id"].toString() + "?api_key=" + key;
            file = object;
        }
        more.insert("n_id", id);
        more.insert("release_name", release);
        more.insert("url", "/subtitle/1-2.zip?api_key=" + key);
        more.insert("match_score", score);
        more.insert("unpack_files", files);
        return more;
    };
    server.route = [&](const QByteArray &target) {
        const QUrl url = QUrl::fromEncoded(target);
        const auto query = url.query();
        if (url.path() == "/api/v2/me") {
            server.answer(200, R"({"usage":{"downloads":{"limit":50,"period":"day","used":)" + QByteArray::number(used) + R"(,"remaining":)" +
                QByteArray::number(50 - used) + R"(,"reset_at":"2099-01-01T00:00:00.000Z"}}})");
        } else if (url.path().startsWith("/subtitle/")) {
            ++used;
            server.answer(200, srt + url.path().toLatin1());
        } else if (url.path().endsWith("/download")) {
            ++used;
            server.answer(409, R"({"status":false,"error":"not_a_single_file"})");
        } else {
            const bool anime = query.contains("Example"), second = query.contains("&page=2&");
            QJsonObject match{{"title", anime ? "Example Anime" : "Sample Show"}, {"confidence", "high"}, {"season", anime ? QJsonValue() : 3},
                              {"episode", anime ? QJsonValue() : 6}, {"absolute_episode", anime ? QJsonValue(7) : QJsonValue()}};
            QJsonArray found;
            if (anime) {
                found = {subtitle("S3", "Example.Anime.S03E07", {listed("a", 3, 7, "Example.Anime.S03E07.ass")}, .6, {{"season", 3}, {"episode", 7}, {"episode_from", 7}, {"episode_end", 7}}),
                         subtitle("Seven", "Example Anime - 07", {listed("b", 0, 0, "Example.Anime.-.07.ass")}, .57, {{"season", 0}, {"episode", 7}, {"episode_from", 7}, {"episode_end", 7}}),
                         subtitle("Late", "Example.Anime.S01E35", {listed("c", 1, 35, "Example.Anime.S01E35.ass")}, .57, {{"season", 1}, {"episode", 7}, {"episode_from", 7}, {"episode_end", 35}}),
                         subtitle("Pack", "Example.Anime.S01", {listed("d", 1, 6, "Example.Anime.S01E06.srt"), listed("e", 1, 7, "Example.Anime.S01E07.srt")}, .23, {{"season", 1}, {"full_season", true}, {"episode_end", 0}})};
            } else if (!second) {
                found = {subtitle("Other", "Sample.Show.S03", {listed("a", 3, 5, "Sample.Show.S03E05.srt")}, .3, {{"season", 3}, {"full_season", true}, {"episode_end", 0}})};
            } else {
                found = {subtitle("Season", "Sample Show, Season 3", {listed("five", 0, 5, "Episode 5.srt"), listed("six", 0, 6, "Episode 6.srt")}, .2,
                                  {{"season", 3}, {"full_season", true}, {"episode", QJsonValue()}, {"episode_end", 0}})};
            }
            if (!query.contains("unpack=1"))
                for (auto entry : found) { auto object = entry.toObject(); object.remove("unpack_files"); entry = object; }
            server.answer(200, QJsonDocument(QJsonObject{{"status", true}, {"match", match}, {"subtitles", found}, {"totalPages", anime ? 1 : 2}, {"currentPage", second ? 2 : 1}}).toJson());
        }
    };
    const auto wait = [](const auto &start) {
        QEventLoop loop;
        SubdlClient::Result result;
        start([&](const SubdlClient::Result &value) { result = value; loop.quit(); });
        QTimer::singleShot(10'000, &loop, &QEventLoop::quit);
        loop.exec();
        return result;
    };
    const auto find = [&](const Subdl::Search &search, int page) {
        return Subdl::results(search, json(wait([&](auto done) { client.search(key, search, page, done); }).data), {});
    };
    const auto pack = Subdl::searchFile("Sample Show 3x06.mkv", "en");
    const auto first = find(pack, 1), second = find(pack, 2);
    CHECK(first && first->rows.isEmpty() && first->more);
    CHECK(second && second->rows.size() == 1 && !second->more && second->rows[0].toMap()["name"] == "Episode 6.srt");
    const auto episode = wait([&](auto done) { client.download(key, second->rows[0].toMap(), done); });
    CHECK(episode.ok() && episode.data.endsWith("/subtitle/Season/six") && server.requests.last().startsWith("GET /subtitle/Season/six HTTP"));

    const auto anime = find(Subdl::searchFile("[Group] Example Anime - 07 (1080p).mkv", "en"), 1);
    CHECK(anime && !anime->more);
    QStringList ids;
    for (const auto &row : anime->rows) ids << row.toMap()["id"].toString();
    CHECK((ids == QStringList{"Seven-b", "Pack-e", "S3-a"}));

    const auto quota = Subdl::accountQuota(json(wait([&](auto done) { client.account(key, done); }).data), QDateTime::currentDateTime());
    CHECK(used == 1 && quota.remaining == 49 && quota.reset.isValid());
    for (const auto &request : std::as_const(server.requests))
        CHECK(!request.left(request.indexOf("\r\n")).contains(key.toLatin1()) && !request.contains("/download"));
    return true;
}
}

int main(int argc, char **argv) {
    // Local requests must not pass through a proxy.
    qputenv("no_proxy", "*");
    QCoreApplication app(argc, argv);
    previousHandler = qInstallMessageHandler(record);
    const bool passed = addresses() && queries() && lists() && quotas() && files() && requests() && conversation();
    if (logged.contains(key.toLatin1())) { qCritical("The key reached the log."); return 1; }
    return passed ? 0 : 1;
}
