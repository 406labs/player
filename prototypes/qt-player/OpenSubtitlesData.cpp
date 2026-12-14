#include "OpenSubtitlesData.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QtEndian>
#include <algorithm>

namespace SubtitleData {

QString fingerprint(const QString &path) {
    QFile file(path);
    constexpr qint64 block = 65536;
    if (!file.open(QIODevice::ReadOnly) || file.size() < 2 * block) return {};
    quint64 hash = file.size();
    for (qint64 offset : {qint64(0), file.size() - block}) {
        if (!file.seek(offset)) return {};
        const QByteArray data = file.read(block);
        if (data.size() != block) return {};
        for (int i = 0; i < block; i += 8)
            hash += qFromLittleEndian<quint64>(data.constData() + i);
    }
    return QString::number(hash, 16).rightJustified(16, '0');
}

bool apiHost(const QString &host) {
    return host == "api.opensubtitles.com" || host == "vip-api.opensubtitles.com";
}

std::optional<QJsonObject> playerCredentials(const QJsonObject &document) {
    // Player originally stored a single account, then moved it into a versioned document.
    const bool wrapped = document.contains("version") || document.contains("openSubtitles");
    if (wrapped && document["version"].toInt() != 1) return {};
    const auto account = wrapped ? document["openSubtitles"].toObject() : document;
    if (!account["apiKey"].isString()) return std::nullopt;
    const auto key = account["apiKey"].toString();
    if (key.isEmpty()) return QJsonObject{};
    QJsonObject result{{"key", key}, {"username", account["username"].toString()}};
    const auto login = account["login"].toObject();
    const auto host = login["baseUrl"].toString("api.opensubtitles.com");
    const auto token = login["token"].toString();
    if (!token.isEmpty() && apiHost(host)) {
        result["token"] = token;
        result["host"] = host;
    }
    return result;
}

// The file request is unauthenticated. Refuse non-service destinations even
// if an otherwise valid API response contains a link to them.
bool downloadUrl(const QUrl &url) {
    const QString host = url.host();
    return url.isValid() && url.scheme() == "https" && url.port(443) == 443 &&
        !url.authority().contains('@') &&
        (host == "opensubtitles.com" || host.endsWith(".opensubtitles.com") ||
         host == "opensubtitles.org" || host.endsWith(".opensubtitles.org"));
}

static QString normalize(QString title) {
    static const QRegularExpression marks(R"(\p{M})"), spaces(R"([^\p{L}\p{N}]+)");
    return title.normalized(QString::NormalizationForm_D).toCaseFolded()
        .remove(marks).replace(spaces, " ").trimmed();
}

Search searchFor(const QString &title, const QString &language, const QVariantMap &hints) {
    Search search;
    search.language = language;
    search.title = title.trimmed();
    static const QRegularExpression pattern(
        R"((?i)(?<![\p{L}\p{N}])(?:s(\d{1,2})[ ._-]*e(\d{1,3})|(\d{1,2})x(\d{1,3}))(?![\p{L}\p{N}]))");
    const auto match = pattern.match(title);
    if (!match.hasMatch()) return search;
    QString series = title.left(match.capturedStart()).replace('.', ' ').replace('_', ' ').trimmed();
    while (series.endsWith('-')) { series.chop(1); series = series.trimmed(); }
    if (normalize(series).isEmpty()) return search;
    const int group = match.capturedStart(1) < 0 ? 3 : 1;
    search.season = match.captured(group).toInt();
    search.episode = match.captured(group + 1).toInt();
    search.title = series;
    search.names.append(normalize(series));

    // Editing the title must also detach hints for the previous show.
    QStringList aliases = hints.value("alternateTitles").toStringList();
    aliases << hints.value("name").toString() << hints.value("sourceTitle").toString();
    for (auto &name : aliases) name = normalize(name);
    aliases.removeAll(QString());
    if (aliases.contains(search.names.first()) && !hints.value("name").toString().isEmpty()) {
        search.title = hints.value("name").toString();
        search.imdb = hints.value("imdb").toInt();
        search.names = aliases;
    }
    return search;
}

QByteArray Search::query(int page) const {
    if (title.isEmpty() && hash.isEmpty()) return {};
    // OpenSubtitles redirects explicit page=1 to the URL without it.
    QMap<QString, QString> fields{{"languages", language}};
    if (page > 1) fields["page"] = QString::number(page);
    if (!title.isEmpty()) fields["query"] = title;
    if (!hash.isEmpty()) fields["moviehash"] = hash;
    if (episode >= 0) {
        fields["season_number"] = QString::number(season);
        fields["episode_number"] = QString::number(episode);
        fields["type"] = "episode";
        if (imdb > 0) fields["parent_imdb_id"] = QString::number(imdb);
    }
    QList<QByteArray> items;
    for (auto it = fields.cbegin(); it != fields.cend(); ++it)
        items.append(it.key().toLatin1() + "=" + QUrl::toPercentEncoding(it.value().toLower()).replace("%20", "+"));
    return items.join('&');
}

static bool accepts(const Search &search, const QJsonObject &details, const QString &release, const QString &file) {
    if (search.episode < 0) return true;
    if (details["season_number"].toInt(search.season) != search.season ||
        details["episode_number"].toInt(search.episode) != search.episode) return false;
    if (search.imdb > 0 && details["parent_imdb_id"].toVariant().toInt() == search.imdb) return true;
    const auto matches = [&](const QString &name) {
        for (const auto &prefix : search.names)
            if (name == prefix || name.startsWith(prefix + " ")) return true;
        return false;
    };
    const auto parent = normalize(details["parent_title"].toString());
    if (!parent.isEmpty()) return matches(parent);
    for (const auto &text : {release, file}) {
        const Search candidate = searchFor(text, {}, {});
        if (candidate.season == search.season && candidate.episode == search.episode &&
            matches(normalize(candidate.title))) return true;
    }
    return false;
}

QVariantList Search::results(const QJsonObject &response, const QVariantList &existing) const {
    QList<QVariantMap> rows;
    for (const auto &entry : response["data"].toArray()) {
        const auto attrs = entry.toObject().value("attributes").toObject();
        const auto details = attrs.value("feature_details").toObject();
        const QString release = attrs.value("release").toString();
        for (const auto &file : attrs["files"].toArray()) {
            const int id = file.toObject().value("file_id").toInt();
            const auto name = file.toObject().value("file_name").toString();
            if (id <= 0 || !accepts(*this, details, release, name)) continue;
            rows.append(QVariantMap{{"id", id}, {"name", name}, {"release", release.isEmpty() ? name : release},
                                    {"language", attrs["language"].toString()}, {"match", attrs["moviehash_match"].toBool()},
                                    {"hearing", attrs["hearing_impaired"].toBool()}, {"downloads", attrs["download_count"].toInt()}});
        }
    }
    std::stable_sort(rows.begin(), rows.end(), [](const QVariantMap &a, const QVariantMap &b) {
        if (a["match"] != b["match"]) return a["match"].toBool();
        return a["downloads"].toInt() > b["downloads"].toInt();
    });
    QVariantList output = existing;
    QSet<int> seen;
    for (const auto &row : existing) seen.insert(row.toMap()["id"].toInt());
    for (const auto &row : std::as_const(rows)) {
        const int id = row["id"].toInt();
        if (seen.contains(id)) continue;
        seen.insert(id);
        output.append(row);
    }
    return output;
}

bool validSubtitle(const QByteArray &data) {
    if (data.isEmpty() || data.size() > MaxBytes || data.contains('\0')) return false;
    static const QRegularExpression cue(
        R"((?m)^[ \t]*\d{1,3}:[0-5]\d:[0-5]\d[,.]\d{1,3}[ \t]*-->[ \t]*\d{1,3}:[0-5]\d:[0-5]\d[,.]\d{1,3}[^\n]*\n[ \t]*\S)");
    return cue.match(QString::fromUtf8(data)).hasMatch();
}

QString cacheFile(const QString &folder, int id) {
    return QDir(folder).filePath(QString("opensubtitles-%1.srt").arg(id));
}

bool saveCache(const QString &path, const QByteArray &data) {
    if (!validSubtitle(data) || QFileInfo(path).isSymLink() || !QDir().mkpath(QFileInfo(path).absolutePath())) return false;
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit();
}

QString saveBeside(const QString &media, const QString &language, int id, const QByteArray &data) {
    QFileInfo info(media);
    if (!info.isFile() || !validSubtitle(data)) return {};
    QString lang = language.toLower().remove(QRegularExpression("[^a-z0-9-]")).left(20);
    if (lang.isEmpty()) lang = "und";
    const QString base = info.completeBaseName() + "." + lang + ".opensubtitles-" + QString::number(id);
    for (int i = 1; i <= 1000; ++i) {
        const QString suffix = i == 1 ? QString() : "-" + QString::number(i);
        QFile file(info.dir().filePath(base + suffix + ".srt"));
        if (file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
            if (file.write(data) == data.size() && file.flush()) return file.fileName();
            file.remove();
            return {};
        }
        if (QFileInfo(file).isSymLink()) continue;
        if (!QFileInfo(file).isFile()) return {};
        if (file.open(QIODevice::ReadOnly) && file.read(MaxBytes + 1) == data) return file.fileName();
    }
    return {};
}
}
