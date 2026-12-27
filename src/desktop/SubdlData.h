#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QUrl>
#include <QVariant>
#include <optional>

// Everything Player reads from or sends to SubDL, apart from the requests themselves.
namespace Subdl {
constexpr int MaxBytes = 5'000'000;
// SubDL calls a match_score of 0.8 or more a confident release match.
constexpr double Confident = 0.8;
constexpr int PageSize = 30;

struct Endpoints {
    QUrl api{QStringLiteral("https://api.subdl.com")}, files{QStringLiteral("https://dl.subdl.com")};
    // SubDL's own hosts over HTTPS. Tests add the address of their local server.
    bool trusts(const QUrl &url) const;
    // The key only ever goes to the two hosts that need it.
    bool takesKey(const QUrl &url) const;
    // The address of one file in a result, or an invalid URL when it isn't SubDL's.
    QUrl file(const QString &link) const;
};

struct Search {
    // A search by file name leaves the title empty, and one by title the file name.
    QString fileName, title, language;
    int season = -1, episode = -1, imdb = 0;
    QString path() const;
    QByteArray query(int page) const;
};

struct Page {
    QVariantList rows;
    // The title SubDL matched, which can differ from the one in the file name.
    QString title;
    // SubDL wasn't sure about the title.
    bool guess = false;
    // Whether SubDL has another page. This one may still have added nothing, because rows
    // for other episodes are left out.
    bool more = false;
};

struct Quota {
    int limit = -1, remaining = -1;
    QDateTime reset;
    bool known() const { return remaining >= 0; }
};

struct Subtitle {
    QByteArray data;
    QString suffix;
};

Search searchFile(const QString &fileName, const QString &language);
Search searchTitle(const QString &title, const QString &language, const QVariantMap &hints);
// Adds a page of results to the rows already shown. Empty when the reply isn't a search result.
std::optional<Page> results(const Search &search, const QJsonObject &response, const QVariantList &existing);

QString languageCode(const QString &language);
QDateTime resetTime(const QString &value, const QDateTime &now);
Quota accountQuota(const QJsonObject &account, const QDateTime &now);

// Checks that the bytes are a text subtitle and converts UTF-16 and UTF-32 to UTF-8.
std::optional<Subtitle> readSubtitle(const QByteArray &bytes);
std::optional<Subtitle> readCache(const QString &folder, const QString &id, QString *path);
QString saveCache(const QString &folder, const QString &id, const Subtitle &subtitle);
QString saveBeside(const QString &media, const QString &language, const QString &id, const Subtitle &subtitle);
}
