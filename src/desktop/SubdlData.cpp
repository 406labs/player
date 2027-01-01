#include "SubdlData.h"
#include "FinishedFiles.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QRegularExpression>
#include <QSet>
#include <QStringDecoder>
#include <QUrlQuery>
#include <algorithm>

namespace Subdl {
namespace {
const QStringList &suffixes() {
    static const QStringList list{"srt", "ass", "ssa", "vtt", "sub"};
    return list;
}

bool sameOrigin(const QUrl &a, const QUrl &b) {
    const auto port = [](const QUrl &url) { return url.port(url.scheme() == "https" ? 443 : 80); };
    return a.scheme() == b.scheme() && a.host() == b.host() && port(a) == port(b);
}

// Identifiers become part of file names and addresses, so nothing else is accepted.
bool safeId(const QString &id, int longest = 64) {
    static const QRegularExpression pattern(R"(\A[A-Za-z0-9_-]+\z)");
    return id.size() <= longest && pattern.match(id).hasMatch();
}
// A file inside an archive is named after both.
constexpr int LongestRow = 129;

QString text(const QJsonValue &value) {
    return value.isDouble() ? QString::number(value.toInteger()) : value.toString();
}

// SubDL sends numbers, numbers as text, or null.
int number(const QJsonValue &value, int missing = -1) {
    if (value.isDouble()) return value.toInt(missing);
    bool valid = false;
    const int result = value.toString().toInt(&valid);
    return valid ? result : missing;
}

bool flag(const QJsonValue &value) { return value.isBool() ? value.toBool() : number(value, 0) > 0; }

QString normalize(QString title) {
    static const QRegularExpression marks(R"(\p{M})"), spaces(R"([^\p{L}\p{N}]+)");
    return title.normalized(QString::NormalizationForm_D).toCaseFolded()
        .remove(marks).replace(spaces, " ").trimmed();
}

struct Tag { int season = -1, episode = -1; qsizetype start = -1; };

Tag episodeTag(const QString &name) {
    static const QRegularExpression pattern(
        R"((?i)(?<![\p{L}\p{N}])(?:s(\d{1,2})[ ._-]*e(\d{1,4})|(\d{1,2})x(\d{1,4}))(?![\p{L}\p{N}]))");
    const auto match = pattern.match(name);
    if (!match.hasMatch()) return {};
    const int group = match.capturedStart(1) < 0 ? 3 : 1;
    return {match.captured(group).toInt(), match.captured(group + 1).toInt(), match.capturedStart()};
}

// Names from the server are only ever shown, on one line.
QString label(const QString &name) {
    static const QRegularExpression controls(R"([\p{C}\s]+)");
    return QString(name).replace(controls, " ").trimmed().left(300);
}

struct Entry { QString id, name, link; bool hearing; int season; };

bool holds(const QJsonObject &file, const Tag &wanted) {
    Tag tag{number(file["season"]), number(file["episode"])};
    if (tag.episode <= 0) tag = episodeTag(file["name"].toString());
    if (tag.episode <= 0) tag = episodeTag(file["release_name"].toString());
    return tag.episode == wanted.episode && (tag.season <= 0 || wanted.season < 0 || tag.season == wanted.season);
}

// One entry for each file that can be used: the wanted episode of a season pack, or every
// version in an archive. An archive that lists no files holds formats Player can't read.
QList<Entry> entries(const QJsonObject &subtitle, const Tag &wanted) {
    const QString id = text(subtitle["n_id"]);
    if (!safeId(id)) return {};
    const int episode = number(subtitle["episode"]), first = number(subtitle["episode_from"]), last = number(subtitle["episode_end"]);
    const bool range = first > 0 && last > first;
    const bool pack = flag(subtitle["full_season"]) || range;
    if (wanted.episode >= 0) {
        const int season = number(subtitle["season"]);
        if (season > 0 && wanted.season >= 0 && season != wanted.season) return {};
        if (range ? wanted.episode < first || wanted.episode > last
                  : !pack && episode > 0 && episode != wanted.episode) return {};
    }
    const auto files = subtitle["unpack_files"].toArray();
    QList<Entry> list;
    for (const auto &value : files) {
        const auto file = value.toObject();
        const auto name = file["name"].toString(), format = file["format"].toString().toLower();
        if (!suffixes().contains(format.isEmpty() ? QFileInfo(name).suffix().toLower() : format)) continue;
        if (wanted.episode >= 0 && (pack || files.size() > 1) && !holds(file, wanted)) continue;
        const auto part = text(file["file_n_id"]), link = file["url"].toString();
        // Only the files of a larger archive differ from what SubDL says about all of it.
        const bool hearing = flag((files.size() > 1 && file.contains("hi") ? file : subtitle)["hi"]);
        if (safeId(part) && !link.isEmpty()) list.append({id + "-" + part, name, link, hearing,
            number(file["season"]) > 0 ? number(file["season"]) : number(subtitle["season"])});
        if (list.size() == 100) break;
    }
    return list;
}

QByteArray field(const char *name, const QString &value) {
    return QByteArray(name) + "=" + QUrl::toPercentEncoding(value);
}

// SubDL's identifiers are case-sensitive, and file names on a Mac or Windows aren't.
QString cacheName(const QString &id) {
    if (id == id.toLower()) return "subdl-" + id;
    return "subdl-" + id + "-" + QCryptographicHash::hash(id.toUtf8(), QCryptographicHash::Sha256).toHex().left(8);
}
}

bool Endpoints::takesKey(const QUrl &url) const {
    return url.isValid() && url.userInfo().isEmpty() && (sameOrigin(url, api) || sameOrigin(url, files));
}

bool Endpoints::trusts(const QUrl &url) const {
    if (takesKey(url)) return true;
    const auto host = url.host();
    return url.isValid() && url.scheme() == "https" && url.port(443) == 443 && !url.authority().contains('@') &&
        (host == "subdl.com" || host.endsWith(".subdl.com"));
}

QUrl Endpoints::file(const QString &link) const {
    const QUrl given(link, QUrl::StrictMode);
    if (link.isEmpty() || !given.isValid()) return {};
    QUrl url = files.resolved(given);
    // A key belongs in the request's headers, never in an address.
    QUrlQuery query(url);
    query.removeAllQueryItems("api_key");
    if (query.isEmpty()) url.setQuery(QString());
    else url.setQuery(query);
    url.setFragment({});
    return trusts(url) ? url : QUrl();
}

QString languageCode(const QString &language) {
    if (language == "pt-br") return "br_pt";
    if (language == "pt-pt") return "pt";
    if (language == "zh-cn") return "zh";
    if (language == "zh-tw") return "zh_bg";
    return language;
}

Search searchFile(const QString &fileName, const QString &language) {
    Search search;
    search.fileName = fileName;
    search.language = language;
    const auto tag = episodeTag(fileName);
    search.season = tag.season;
    search.episode = tag.episode;
    return search;
}

Search searchTitle(const QString &title, const QString &language, const QVariantMap &hints) {
    Search search;
    search.language = language;
    search.title = title.trimmed();
    const auto tag = episodeTag(title);
    if (tag.episode < 0) return search;
    QString series = title.left(tag.start).replace('.', ' ').replace('_', ' ').trimmed();
    while (series.endsWith('-')) { series.chop(1); series = series.trimmed(); }
    const auto name = normalize(series);
    if (name.isEmpty()) return search;
    search.season = tag.season;
    search.episode = tag.episode;
    search.title = series;
    // Editing the title must also detach hints for the previous show.
    QStringList aliases = hints.value("alternateTitles").toStringList();
    aliases << hints.value("name").toString() << hints.value("sourceTitle").toString();
    for (const auto &alias : std::as_const(aliases)) {
        if (normalize(alias) != name || hints.value("name").toString().isEmpty()) continue;
        search.title = hints.value("name").toString();
        search.imdb = hints.value("imdb").toInt();
        break;
    }
    return search;
}

QString Search::path() const {
    return fileName.isEmpty() ? "/api/v2/subtitles/search" : "/api/v2/files/search";
}

QByteArray Search::query(int page) const {
    QList<QByteArray> fields;
    if (!fileName.isEmpty()) {
        // Any other engine spends the one AI match a free key gets each month, even on a clear
        // name. Without unpack, SubDL doesn't say which files an archive holds.
        fields << field("filename", fileName) << "engine=local" << "unpack=1";
    } else {
        if (title.isEmpty()) return {};
        if (episode >= 0 && imdb > 0) fields << "imdb_id=tt" + QByteArray::number(imdb).rightJustified(7, '0');
        else fields << field("film_name", title);
        if (episode >= 0) fields << "type=tv" << "season=" + QByteArray::number(season) << "episode=" + QByteArray::number(episode);
    }
    if (page > 1) fields << "page=" + QByteArray::number(page);
    fields << field("languages", languageCode(language)) << "subs_per_page=" + QByteArray::number(PageSize);
    return fields.join('&');
}

std::optional<Page> results(const Search &search, const QJsonObject &response, const QVariantList &existing) {
    if (!response["subtitles"].isArray()) return {};
    const auto match = response["match"].toObject();
    Page page;
    page.title = label(match["title"].toString());
    if (page.title.isEmpty()) page.title = label(response["results"].toArray().first().toObject()["name"].toString());
    Tag wanted{search.season, search.episode};
    // SubDL reads more file names than Player does. Anime often has one number for all seasons.
    if (!search.fileName.isEmpty()) {
        if (number(match["episode"]) > 0) wanted = {number(match["season"]), number(match["episode"])};
        else if (number(match["absolute_episode"]) > 0) wanted = {-1, number(match["absolute_episode"])};
    }
    const bool absolute = wanted.season < 0 && wanted.episode > 0;
    page.guess = match["confidence"].toString() == "low";

    const auto subtitles = response["subtitles"].toArray();
    QList<QVariantMap> rows;
    for (const auto &value : subtitles) {
        const auto subtitle = value.toObject();
        const double score = subtitle["match_score"].toDouble();
        for (const auto &entry : entries(subtitle, wanted)) {
            const auto name = label(entry.name), release = label(subtitle["release_name"].toString());
            rows.append(QVariantMap{{"id", entry.id}, {"link", entry.link}, {"name", name}, {"release", release.isEmpty() ? name : release},
                                    {"language", search.language}, {"score", score}, {"match", score >= Confident},
                                    {"hearing", entry.hearing}, {"later", absolute && entry.season > 1}});
        }
    }
    std::stable_sort(rows.begin(), rows.end(), [](const QVariantMap &a, const QVariantMap &b) {
        // “Show - 05” is episode 5 of season 1, unless a later season keeps counting.
        if (a["later"] != b["later"]) return b["later"].toBool();
        return a["score"].toDouble() > b["score"].toDouble();
    });
    page.rows = existing;
    QSet<QString> seen;
    for (const auto &row : existing) seen.insert(row.toMap()["id"].toString());
    for (const auto &row : std::as_const(rows)) {
        const auto id = row["id"].toString();
        if (seen.contains(id)) continue;
        seen.insert(id);
        page.rows.append(row);
    }
    page.more = number(response["totalPages"]) > number(response["currentPage"]);
    return page;
}

QDateTime resetTime(const QString &value, const QDateTime &now) {
    bool numeric = false;
    const qint64 count = value.trimmed().toLongLong(&numeric);
    if (!numeric) {
        const auto time = QDateTime::fromString(value.trimmed(), Qt::ISODate);
        return time.isValid() && time > now ? time : QDateTime();
    }
    if (count <= 0) return {};
    // A moment in milliseconds or seconds, or the seconds left.
    const auto time = count > 100'000'000'000 ? QDateTime::fromMSecsSinceEpoch(count)
        : count > 1'000'000'000 ? QDateTime::fromSecsSinceEpoch(count) : now.addSecs(count);
    return time > now && time < now.addDays(32) ? time : QDateTime();
}

Quota accountQuota(const QJsonObject &account, const QDateTime &now) {
    const auto downloads = account["usage"].toObject()["downloads"].toObject();
    Quota quota{number(downloads["limit"]), number(downloads["remaining"]), {}};
    for (const auto *key : {"reset_at", "resets_at", "reset", "period_end"}) {
        quota.reset = resetTime(downloads[QLatin1StringView(key)].toVariant().toString(), now);
        if (quota.reset.isValid()) break;
    }
    return quota;
}

std::optional<Subtitle> readSubtitle(const QByteArray &bytes) {
    if (bytes.isEmpty() || bytes.size() > MaxBytes) return {};
    Subtitle subtitle{bytes, {}};
    const auto encoding = QStringConverter::encodingForData(bytes);
    if (encoding && *encoding != QStringConverter::Utf8) {
        QStringDecoder decoder(*encoding);
        const QString decoded = decoder(bytes);
        if (decoder.hasError()) return {};
        subtitle.data = decoded.toUtf8();
    }
    // Eight-bit encodings stay as they are, because mpv detects them from the text.
    if (subtitle.data.contains('\0') || subtitle.data.size() > MaxBytes) return {};
    const auto content = QString::fromUtf8(subtitle.data);
    static const QRegularExpression srt(
        R"((?m)^[ \t]*\d{1,3}:[0-5]\d:[0-5]\d[,.]\d{1,3}[ \t]*-->[ \t]*\d{1,3}:[0-5]\d:[0-5]\d[,.]\d{1,3}[^\n]*\n[ \t]*\S)");
    static const QRegularExpression vtt(
        R"((?m)^[ \t]*(?:\d{1,3}:)?[0-5]\d:[0-5]\d\.\d{3}[ \t]+-->[ \t]+(?:\d{1,3}:)?[0-5]\d:[0-5]\d\.\d{3}[^\n]*\n[ \t]*\S)");
    static const QRegularExpression events(R"((?mi)^\[Events\]\s*$)"),
        dialogue(R"((?m)^Dialogue:[^,\n]*,[ \t]*\d+:[0-5]\d:[0-5]\d[.:]\d{2},[ \t]*\d+:[0-5]\d:[0-5]\d[.:]\d{2},)"),
        oldStyles(R"((?mi)^\[V4 Styles\]\s*$)"), frames(R"((?m)^\{\d+\}\{\d+\}[^\s{])");
    // An ASS line can quote anything, so look for its sections first.
    if (events.match(content).hasMatch() && dialogue.match(content).hasMatch())
        subtitle.suffix = oldStyles.match(content).hasMatch() ? "ssa" : "ass";
    else if (QStringView(content).trimmed().startsWith(u"WEBVTT") && vtt.match(content).hasMatch()) subtitle.suffix = "vtt";
    else if (srt.match(content).hasMatch()) subtitle.suffix = "srt";
    else if (frames.match(content).hasMatch()) subtitle.suffix = "sub";
    else return {};
    return subtitle;
}

std::optional<Subtitle> readCache(const QString &folder, const QString &id, QString *path) {
    for (const auto &suffix : suffixes()) {
        QFile file(QDir(folder).filePath(cacheName(id) + "." + suffix));
        if (QFileInfo(file).isSymLink() || !file.open(QIODevice::ReadOnly)) continue;
        auto subtitle = readSubtitle(file.read(MaxBytes + 1));
        if (!subtitle || subtitle->suffix != suffix) continue;
        *path = file.fileName();
        return subtitle;
    }
    return {};
}

QString saveCache(const QString &folder, const QString &id, const Subtitle &subtitle) {
    if (!safeId(id, LongestRow) || !suffixes().contains(subtitle.suffix) || !QDir().mkpath(folder)) return {};
    const auto path = QDir(folder).filePath(cacheName(id) + "." + subtitle.suffix);
    if (QFileInfo(path).isSymLink()) return {};
    const auto saved = FinishedFiles::persist([&] { return FinishedFiles::replace(path, subtitle.data); });
    return saved == FinishedFiles::Outcome::Done ? path : QString();
}

QString saveBeside(const QString &media, const QString &language, const QString &id, const Subtitle &subtitle) {
    const QFileInfo info(media);
    if (!info.isFile() || !safeId(id, LongestRow) || !suffixes().contains(subtitle.suffix)) return {};
    static const QRegularExpression unsafe("[^a-z0-9-]");
    QString lang = language.toLower().remove(unsafe).left(20);
    if (lang.isEmpty()) lang = "und";
    const QString base = info.completeBaseName() + "." + lang + ".subdl-" + id;
    for (int i = 1; i <= 1000; ++i) {
        const QString copy = i == 1 ? QString() : "-" + QString::number(i);
        QFile file(info.dir().filePath(base + copy + "." + subtitle.suffix));
        if (file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
            if (file.write(subtitle.data) == subtitle.data.size() && file.flush()) return file.fileName();
            file.remove();
            return {};
        }
        if (QFileInfo(file).isSymLink()) continue;
        if (!QFileInfo(file).isFile()) return {};
        if (file.open(QIODevice::ReadOnly) && file.read(MaxBytes + 1) == subtitle.data) return file.fileName();
    }
    return {};
}
}
