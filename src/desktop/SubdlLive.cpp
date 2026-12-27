#include "SubdlClient.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QTemporaryDir>
#include <cstdio>

// Checks SubDL itself with a real key, by hand and never from CTest:
//   subdl-live path/to/key-file account
//   subdl-live path/to/key-file file <language> <file name>
//   subdl-live path/to/key-file title <language> <title> [page] [IMDb number]
//   subdl-live path/to/key-file download <language> <file name> <row>
// The key is read from the file and never printed. Only `download` uses the daily allowance.
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    QString key;
    const auto say = [&key](QString line) {
        if (!key.isEmpty()) line.replace(key, "[key]");
        std::printf("%s\n", line.toUtf8().constData());
    };
    QFile file(args.value(1));
    if (args.size() < 3 || !file.open(QIODevice::ReadOnly)) { say("usage: subdl-live key-file account|file|title|download …"); return 2; }
    key = QString::fromLatin1(file.readAll()).trimmed();
    QNetworkAccessManager network;
    SubdlClient client(&network, "1.10.0");
    const auto wait = [](const auto &start) {
        QEventLoop loop;
        QElapsedTimer clock;
        clock.start();
        SubdlClient::Result result;
        start([&](const SubdlClient::Result &value) { result = value; loop.quit(); });
        loop.exec();
        std::printf("HTTP %d in %lld ms\n", result.code, clock.elapsed());
        return result;
    };
    // The fields of a reply without their values, which shows how SubDL's answers differ from its docs.
    const auto shape = [&say](const QString &name, const QJsonObject &object) { say(name + ": " + object.keys().join(' ')); };
    const auto quota = [&say](const Subdl::Quota &value) {
        say(QString("quota: %1 of %2, reset %3").arg(value.remaining).arg(value.limit).arg(value.reset.toUTC().toString(Qt::ISODate)));
    };
    const auto mode = args[2];
    if (mode == "account") {
        const auto result = wait([&](auto done) { client.account(key, done); });
        const auto answer = QJsonDocument::fromJson(result.data).object();
        say(SubdlClient::explain(result, SubdlClient::Account));
        say(QString::fromUtf8(QJsonDocument(answer["usage"].toObject()).toJson()));
        shape("account", answer);
        quota(result.quota);
        quota(Subdl::accountQuota(answer, QDateTime::currentDateTime()));
        return !result.ok();
    }
    const auto language = args.value(3), text = args.value(4);
    const int page = mode == "title" ? qMax(1, args.value(5).toInt()) : 1;
    const auto search = mode == "title"
        ? Subdl::searchTitle(text, language, args.size() > 6 ? QVariantMap{{"name", text.section(' ', 0, -2)}, {"sourceTitle", text.section(' ', 0, -2)}, {"imdb", args[6]}} : QVariantMap())
        : Subdl::searchFile(text, language);
    say(search.path() + '?' + QString::fromLatin1(search.query(page)));
    const auto result = wait([&](auto done) { client.search(key, search, page, done); });
    quota(result.quota);
    if (!result.ok()) { say(SubdlClient::explain(result, SubdlClient::Searching)); return 1; }
    const auto answer = QJsonDocument::fromJson(result.data).object();
    shape("reply", answer);
    say("match: " + QString::fromUtf8(QJsonDocument(answer["match"].toObject()).toJson(QJsonDocument::Compact)));
    const auto subtitles = answer["subtitles"].toArray();
    if (!subtitles.isEmpty()) {
        auto first = subtitles.first().toObject();
        const auto files = first.take("unpack_files").toArray();
        say("first: " + QString::fromUtf8(QJsonDocument(first).toJson(QJsonDocument::Compact)));
        say(QString("first has %1 files: ").arg(files.size()) + QString::fromUtf8(QJsonDocument(files.first().toObject()).toJson(QJsonDocument::Compact)));
    }
    int packs = 0, listed = 0;
    for (const auto &value : subtitles) {
        const auto subtitle = value.toObject();
        packs += subtitle["full_season"].toBool();
        listed += !subtitle["unpack_files"].toArray().isEmpty();
    }
    const auto found = Subdl::results(search, answer, {});
    if (!found) { say("not a search result"); return 1; }
    say(QString("%1 subtitles, %2 packs, %3 with files, %4 rows for “%5”, more: %6").arg(subtitles.size()).arg(packs).arg(listed)
            .arg(found->rows.size()).arg(found->title, found->more ? "yes" : "no"));
    int number = 0;
    for (const auto &value : found->rows) {
        const auto row = value.toMap();
        say(QString("%1  %2 %3 %4 | %5 | %6").arg(number).arg(row["score"].toDouble(), 0, 'f', 2).arg(row["match"].toBool() ? "*" : " ", row["id"].toString(), row["release"].toString(), row["name"].toString()));
        if (++number == 12) break;
    }
    if (mode != "download") return 0;
    const auto row = found->rows.value(args.value(5).toInt()).toMap();
    if (row.isEmpty()) return 1;
    const auto download = wait([&](auto done) { client.download(key, row, done); });
    quota(download.quota);
    if (!download.ok()) { say(SubdlClient::explain(download, SubdlClient::Downloading)); return 1; }
    const auto subtitle = Subdl::readSubtitle(download.data);
    if (!subtitle) { say("not a subtitle: " + QString::fromLatin1(download.data.left(16).toHex(' '))); return 1; }
    QTemporaryDir folder;
    say(QString("%1 bytes of %2, cached: %3").arg(subtitle->data.size()).arg(subtitle->suffix, Subdl::saveCache(folder.path(), row["id"].toString(), *subtitle).isEmpty() ? "no" : "yes"));
    return 0;
}
