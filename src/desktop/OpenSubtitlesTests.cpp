#include "OpenSubtitlesData.h"
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>

#define CHECK(cond) do { if (!(cond)) { qCritical() << "Failed line" << __LINE__ << #cond; return 1; } } while (false)

using namespace SubtitleData;

int main() {
    QTemporaryDir dir;
    CHECK(dir.isValid());
    const auto movie = dir.filePath("Episode 1.mkv");
    auto write = [](const QString &path, const QByteArray &bytes) {
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
    };
    auto read = [](const QString &path) {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    };
    QByteArray bytes(196608, 0);
    bytes[0] = bytes[1] = 1;
    bytes[90000] = char(255);
    bytes[bytes.size() - 65536] = 2;
    CHECK(write(movie, bytes));
    CHECK(fingerprint(movie) == "0000000000030103");
    CHECK(write(movie, QByteArray(131072, char(255))));
    CHECK(fingerprint(movie) == "000000000001c000");
    CHECK(write(movie, QByteArray(131071, 0)));
    CHECK(fingerprint(movie).isEmpty());

    CHECK(apiHost("vip-api.opensubtitles.com") && apiHost("api.opensubtitles.com"));
    CHECK(!apiHost("not-api.opensubtitles.com"));
    const QJsonObject legacy{{"apiKey","example"},{"username","viewer"}};
    auto restored = playerCredentials(legacy);
    CHECK(restored && restored->value("key") == "example" && restored->value("username") == "viewer" && !restored->contains("token"));
    auto account = legacy;
    account["login"] = QJsonObject{{"token","session"},{"baseUrl","vip-api.opensubtitles.com"}};
    QJsonObject wrapper{{"version",1},{"openSubtitles",account},{"otherService","ignored"}};
    restored = playerCredentials(wrapper);
    CHECK(restored && restored->value("host") == "vip-api.opensubtitles.com" && restored->value("token") == "session" && restored->size() == 4);
    wrapper["version"] = 2;
    CHECK(!playerCredentials(wrapper));
    CHECK(!playerCredentials({}));
    const auto empty = playerCredentials({{"apiKey",""}});
    CHECK(empty && empty->isEmpty());
    account["login"] = QJsonObject{{"token","session"}};
    restored = playerCredentials(account);
    CHECK(restored && restored->value("host") == "api.opensubtitles.com");
    account["login"] = QJsonObject{{"token","session"},{"baseUrl","invalid.example"}};
    CHECK(playerCredentials(account) == playerCredentials(legacy));
    CHECK(downloadUrl(QUrl("https://files.opensubtitles.com/file")));
    CHECK(!downloadUrl(QUrl("https://opensubtitles.com.evil.example/file")));
    CHECK(!downloadUrl(QUrl("https://bad@files.opensubtitles.com/file")));
    CHECK(!downloadUrl(QUrl("https://files.opensubtitles.com:8000/file")));
    CHECK(!downloadUrl(QUrl("http://files.opensubtitles.org/file")));

    auto search = searchFor("Suits.S03E06.1080p", "es", {});
    CHECK(search.query(1) == "episode_number=6&languages=es&query=suits&season_number=3&type=episode");
    CHECK(search.query(2) == "episode_number=6&languages=es&page=2&query=suits&season_number=3&type=episode");
    CHECK(searchFor("Suits_3x06", "es", {}).query(2) == search.query(2));
    CHECK(searchFor("Suits s3 e6", "es", {}).query(2) == search.query(2));
    CHECK(searchFor("1917 + 2", "en", {}).query(1) == "languages=en&query=1917+%2B+2");
    CHECK(searchFor("S03E06", "en", {}).episode == -1);
    CHECK(searchFor({}, "en", {}).query(1).isEmpty());
    search.hash = "example";
    CHECK(search.query(1) == "episode_number=6&languages=es&moviehash=example&query=suits&season_number=3&type=episode");
    CHECK(search.query(2).contains("moviehash=example"));
    const auto response = QJsonDocument::fromJson(R"({"data":[
      {"attributes":{"release":"Suits.S03E06","files":[{"file_id":1}]}},
      {"attributes":{"release":"Some other show S03E06","files":[{"file_id":2}]}},
      {"attributes":{"moviehash_match":true,"feature_details":{"parent_title":"Suits","episode_number":7},"files":[{"file_id":3}]}},
      {"attributes":{"moviehash_match":true,"feature_details":{"parent_title":"Suits","episode_number":6},"files":[{"file_id":4}]}},
      {"attributes":{"release":"Suits.S03E06","files":[{"file_id":1}]}},
      {"attributes":{"feature_details":{"parent_imdb_id":42,"episode_number":6},"files":[{"file_id":5}]}}
    ]})").object();
    const auto rows = search.results(response, {});
    CHECK(rows.size() == 2);
    CHECK(rows.first().toMap()["id"].toInt() == 4);
    CHECK(rows.last().toMap()["id"].toInt() == 1);
    CHECK(search.results(response, rows) == rows);
    QVariantMap hints{{"name", "Suits"}, {"sourceTitle", "Suits ES"}, {"imdb", "00042"}};
    auto corrected = searchFor("Suits ES 3x06", "es", hints);
    CHECK(corrected.query(1).contains("parent_imdb_id=42&query=suits"));
    CHECK(corrected.results(response, {}).size() == 3);
    CHECK(!searchFor("Another 3x06", "es", hints).query(1).contains("imdb"));

    const auto cache = cacheFile(dir.filePath("cache"), 42);
    const QByteArray srt = "1\r\n00:00:01,000 --> 00:00:02,000\r\nHello\r\n";
    CHECK(!saveCache(cache, "<html>Error</html>"));
    CHECK(!QFileInfo::exists(cache));
    CHECK(!validSubtitle(QByteArray(MaxBytes + 1, 'x') + srt));
    CHECK(saveCache(cache, srt));
    CHECK(read(cache) == srt);
    const auto existing = dir.filePath("Episode 1.en.opensubtitles-42.srt");
    CHECK(write(existing, "manual edit"));
    const auto saved = saveBeside(movie, "../EN", 42, srt);
    CHECK(saved == dir.filePath("Episode 1.en.opensubtitles-42-2.srt"));
    CHECK(read(existing) == "manual edit");
    CHECK(read(saved) == srt);
    CHECK(saveBeside(movie, "en", 42, srt) == saved);
    CHECK(saveBeside(dir.filePath("missing.mkv"), "en", 42, srt).isEmpty());
    CHECK(read(cache) == srt);
    qInfo() << "OpenSubtitles fingerprint, URL, query, episode filtering, cache and collision checks passed";
    return 0;
}
