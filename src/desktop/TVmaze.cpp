#include "TVmaze.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QQueue>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QSet>
#include <QtMath>
#include <algorithm>

namespace {
constexpr int day = 86400;
constexpr int maxBody = 12 << 20;
constexpr int cacheLimit = 96 << 20;
const QString api = "https://api.tvmaze.com";
const QStringList cardOptions = {"posters", "episodeDetails", "stills", "progress", "missing", "details"};

QString normalized(QString value) {
    static const QRegularExpression marks(R"([\p{M}’'ʼ\x60])"), gaps(R"([^\p{L}\p{N}]+)");
    return value.normalized(QString::NormalizationForm_D).toCaseFolded().remove(marks).replace(gaps, " ").simplified();
}

QString summary(const QJsonObject &item) {
    static const QRegularExpression tags("<[^>]*>");
    return item["summary"].toString().replace(tags, " ").replace("&nbsp;", " ").replace("&quot;", "\"")
        .replace("&rsquo;", "’").replace("&#39;", "'").replace("&apos;", "'").replace("&ndash;", "–")
        .replace("&mdash;", "—").replace("&lt;", "<").replace("&gt;", ">").replace("&amp;", "&").simplified();
}

QString folderTitle(const QFileInfo &file) {
    static const QRegularExpression season(R"((?i)^(season|temporada|s)[ ._-]*\d+$)");
    auto folder = file.dir();
    if (season.match(folder.dirName()).hasMatch()) folder = QDir(QFileInfo(folder.path()).path());
    return folder.dirName();
}

// Episode numbers are ordered by season, then episode. Season zero is specials in air order.
using Ref = QPair<int, int>;
struct Tag {
    QList<Ref> refs;
    QString prefix, suffix;
};

Tag parseTag(const QString &name) {
    static const QRegularExpression pattern(R"((?i)(?<![\p{L}\p{N}])(?:s(\d{1,2})[ ._-]*e(\d{1,3})|(\d{1,2})x(\d{1,3})))");
    static const QRegularExpression extra(R"((?i)^(?:[ ._]?-?[ ._]?e|[ ._]?[-–][ ._]?)(\d{1,3})(?![\p{L}\p{N}]))");
    static const QRegularExpression edge("^[ ._–—-]+|[ ._–—-]+$");
    const auto m = pattern.match(name);
    if (!m.hasMatch()) return {};
    const int group = m.capturedStart(1) >= 0 ? 1 : 3;
    const int season = m.captured(group).toInt();
    int last = m.captured(group + 1).toInt();
    Tag result{{{season, last}}, name.left(m.capturedStart()).remove(edge).replace('.', ' ').replace('_', ' '),
               name.mid(m.capturedEnd())};
    while (result.refs.size() < 8) {
        const auto tail = extra.match(result.suffix);
        if (!tail.hasMatch()) break;
        const int next = tail.captured(1).toInt();
        const bool range = tail.captured().contains('-') || tail.captured().contains(QChar(0x2013));
        if (next <= last || next - last > (range ? 7 : 1)) break;
        while (last < next) result.refs.append({season, ++last});
        result.suffix.remove(0, tail.capturedLength());
    }
    if (!result.suffix.isEmpty() && result.suffix.front().isLetterOrNumber()) return {};
    result.suffix.remove(edge).replace('.', ' ').replace('_', ' ');
    return result;
}

QDateTime airTime(const QJsonObject &episode) {
    auto stamp = QDateTime::fromString(episode["airstamp"].toString(), Qt::ISODate);
    if (!stamp.isValid()) stamp = QDateTime::fromString(episode["airdate"].toString() + "T00:00:00Z", Qt::ISODate);
    return stamp;
}

struct Catalog {
    QMap<Ref,QJsonObject> episodes;
    QMap<Ref,QString> titles;
    QString show;
    mutable QHash<QString,QList<Ref>> byName;

    Catalog() = default;
    Catalog(QString name, const QJsonArray &all) : show(normalized(name)) {
        QList<QJsonObject> specials;
        for (const auto &value : all) {
            const auto ep = value.toObject();
            Ref ref{ep["season"].toInt(), ep["number"].toInt()};
            if (ep["id"].toInt() <= 0) continue;
            if (ref.first <= 0 || ref.second <= 0 || ep["type"].toString("regular") != "regular") {
                specials.append(ep);
                continue;
            }
            episodes[ref] = ep;
            const auto title = normalized(ep["name"].toString());
            if (title.size() >= 5 || title.contains(' ')) titles[ref] = " " + title + " ";
        }
        std::sort(specials.begin(), specials.end(), [](const auto &a, const auto &b) {
            if (airTime(a) != airTime(b)) return airTime(a) < airTime(b);
            return a["id"].toInt() < b["id"].toInt();
        });
        int n = 0;
        for (const auto &special : specials) episodes[{0, ++n}] = special;
    }

    QList<Ref> refs(const QString &file) const {
        auto found = byName.constFind(file);
        if (found != byName.cend()) return *found;
        const QString base = QFileInfo(file).completeBaseName();
        const auto tag = parseTag(base);
        QList<Ref> matches;
        if (tag.refs.isEmpty()) {
            QString name = normalized(base);
            if (name.startsWith(show + " ")) name.remove(0, show.size() + 1);
            name = " " + name + " ";
            // A unique longest episode title is required to identify an unnumbered file.
            int best = 0;
            for (auto it = titles.cbegin(); it != titles.cend(); ++it) {
                if (it->size() < best || !name.contains(*it)) continue;
                if (it->size() > best) matches.clear();
                best = it->size();
                matches.append(it.key());
            }
            if (matches.size() > 1) matches.clear();
        } else {
            for (auto ref : tag.refs) if (episodes.contains(ref)) matches.append(ref);
        }
        if (byName.size() > 4096) byName.clear();
        byName.insert(file, matches);
        return matches;
    }

    void progress(QVariantMap &card, const QStringList &files, const QStringList &finished, bool missing, bool counts) const {
        QSet<Ref> present, watched;
        QSet<int> seasons;
        const QSet<QString> done(finished.begin(), finished.end());
        for (const auto &file : files) {
            for (auto ref : refs(file)) {
                if (!ref.first) continue;
                seasons.insert(ref.first);
                present.insert(ref);
                if (done.contains(file)) watched.insert(ref);
            }
        }
        QMap<int,QPair<int,int>> totals;
        QStringList gaps, progress;
        const auto now = QDateTime::currentDateTimeUtc();
        for (auto it = episodes.cbegin(); it != episodes.cend(); ++it) {
            const auto ref = it.key();
            if (!seasons.contains(ref.first)) continue;
            const auto date = airTime(*it);
            if (!date.isValid() || date > now) continue;
            auto &total = totals[ref.first];
            ++total.second;
            if (watched.contains(ref)) ++total.first;
            if (missing && !present.contains(ref))
                gaps << QString("S%1E%2").arg(ref.first, 2, 10, QChar('0')).arg(ref.second, 2, 10, QChar('0'));
        }
        if (!gaps.isEmpty()) {
            card["missing"] = TVmaze::tr("Missing %1").arg(gaps.mid(0,6).join(", ")) +
                              (gaps.size() > 6 ? TVmaze::tr(" +%1 more").arg(gaps.size() - 6) : QString());
        }
        if (counts) {
            for (auto it = totals.cbegin(); it != totals.cend(); ++it)
                progress << TVmaze::tr("Season %1 · %2 of %3 watched").arg(it.key()).arg(it->first).arg(it->second);
            card["progress"] = progress.join("   ");
        }
    }
};

QString publicLink(const QString &link) {
    const QUrl url(link);
    return url.scheme() == "https" && (url.host() == "www.tvmaze.com" || url.host() == "tvmaze.com") &&
        url.userInfo().isEmpty() && url.port(443) == 443 ? url.toString() : QString();
}

QVariantMap brief(const QJsonObject &show) {
    auto network = show["network"]["name"].toString();
    if (network.isEmpty()) network = show["webChannel"]["name"].toString();
    return {{"name", show["name"].toString()}, {"id", show["id"].toInt()}, {"network", network},
            {"url", publicLink(show["url"].toString())}, {"year", show["premiered"].toString().left(4)}};
}

QString searchUrl(const QString &term) {
    return api + "/search/shows?q=" + QString::fromLatin1(QUrl::toPercentEncoding(term));
}
QString shows(int id) { return api + "/shows/" + QString::number(id); }
QString key(const QString &url) { return QCryptographicHash::hash(url.toUtf8(), QCryptographicHash::Sha256).toHex(); }

bool write(const QString &path, const QByteArray &bytes) {
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
}

QString picture(const QString &path) { return "image://tvmaze/" + QFileInfo(path).fileName(); }

} // namespace

QImage TVmazeImages::requestImage(const QString &id, QSize *size, const QSize &requested) {
    QImageReader reader(directory + "/" + QFileInfo(id).fileName());
    // A response is saved without its type in the name.
    reader.setDecideFormatFromContent(true);
    const auto original = reader.size();
    if (size) *size = original;
    if (!original.isEmpty() && !requested.isEmpty()) {
        const double scale = std::max(double(requested.width()) / original.width(), double(requested.height()) / original.height());
        if (scale < 1) reader.setScaledSize({qCeil(original.width() * scale), qCeil(original.height() * scale)});
    }
    return reader.read();
}

QVariantMap TVmaze::parse(const QString &path) {
    const QFileInfo file(path);
    const auto tag = parseTag(file.completeBaseName());
    if (tag.refs.isEmpty()) return {};
    return {{"name", normalized(tag.prefix).isEmpty() ? folderTitle(file) : tag.prefix},
            {"season", tag.refs.first().first}, {"episode", tag.refs.first().second}, {"suffix", tag.suffix}};
}

QString TVmaze::suggestedTitle(const QString &path) const {
    return parse(path).value("name", folderTitle(QFileInfo(path))).toString();
}

struct TVmaze::State {
    TVmaze *owner;
    QSettings settings;
    QVariantMap options;
    QVariantMap overrides;
    QDir cache;
    QNetworkAccessManager *network;
    QTimer timer;
    QNetworkReply *active = nullptr;
    QQueue<QString> queue;
    QHash<QString,QSet<QString>> waiting;
    QHash<QString,int> retries;
    struct Entry {
        QJsonDocument data;
        QString image;
        qint64 expires = 0;
    };
    QHash<QString,Entry> responses;
    // Each file registers only the kind of lookup the caller opted into.
    enum Purpose { History = 1, Navigation = 2, Subtitles = 4 };
    QHash<QString,int> purposes;
    QHash<QString,QJsonObject> matched;
    QHash<int,Catalog> catalogs;
    QHash<int,QStringList> aliases;
    int revision = 0;
    QString query;
    bool searching = false;
    QVariantList results;
    QString error;

    State(TVmaze *owner, const QString &directory, QNetworkAccessManager *transport)
        : owner(owner), cache(directory), network(transport ? transport : new QNetworkAccessManager(owner)) {
        settings.beginGroup("tvmaze");
        auto saved = settings.value("options").toMap();
        const QStringList keys = cardOptions + QStringList{"highResolution", "cast", "order", "hints", "aliases"};
        for (const auto &name : keys) options[name] = saved.value(name).toBool();
        overrides = settings.value("overrides").toMap();
        timer.setSingleShot(true);
        QObject::connect(&timer, &QTimer::timeout, owner, [this] { dispatch(); });
    }
    ~State() { cancel(); }
    bool on(const QString &name) const { return options.value(name).toBool(); }
    bool cards() const {
        return std::any_of(cardOptions.begin(), cardOptions.end(), [this](const auto &name) { return on(name); });
    }
    QString scope(const QString &file) const {
        const auto episode = TVmaze::parse(file);
        const QFileInfo info(file);
        // A folder title alone can't tell us which loose video a manual match belongs to.
        if (episode.isEmpty()) return key("file:" + info.absoluteFilePath());
        return key(normalized(episode.value("name").toString()) + "@" + info.absolutePath());
    }
    void cancel() {
        if (active) {
            active->disconnect(owner);
            active->abort();
            active->deleteLater();
            active = nullptr;
        }
        queue.clear();
        waiting.clear();
        retries.clear();
    }
    void reset() {
        cancel();
        query.clear(); searching = false;
        results.clear(); error.clear();
        matched.clear(); purposes.clear(); catalogs.clear(); aliases.clear();
        emit owner->searchChanged();
        emit owner->settingsChanged();
        notify();
    }
    void notify() {
        ++revision;
        emit owner->changed();
    }
    QString body(const QString &url) const { return cache.filePath(key(url) + ".body"); }
    // The only lookup where "not found" is an answer worth keeping.
    static bool missing(const QString &url) { return url.contains("/episodebynumber?"); }
    void prune(bool all) {
        auto files = cache.entryInfoList({"*.body"}, QDir::Files | QDir::NoSymLinks, QDir::Time);
        qint64 total = 0;
        for (const auto &file : files) {
            total += file.size();
            if (all || total > cacheLimit) {
                QFile::remove(file.absoluteFilePath());
                QFile::remove(file.absoluteFilePath() + ".etag");
            }
        }
    }
    // Re-evaluate only the cards that need a reply. Shared requests are sent once.
    Entry load(const QString &url, const QString &file, int ttl, bool image = false) {
        const auto now = QDateTime::currentSecsSinceEpoch();
        auto it = responses.find(url);
        if (it == responses.end()) {
            Entry entry;
            QFile disk(body(url));
            if (disk.size() > 0 && disk.size() <= maxBody && disk.open(QIODevice::ReadOnly)) {
                if (image) entry.image = picture(disk.fileName());
                else entry.data = QJsonDocument::fromJson(disk.readAll());
                // A saved miss is checked again after a day, as it is while Player stays open.
                // It still answers at once, so the card doesn't wait for that check.
                const int life = missing(url) && entry.data.isArray() ? std::min(ttl, day) : ttl;
                if (image || !entry.data.isNull()) entry.expires = disk.fileTime(QFile::FileModificationTime).toSecsSinceEpoch() + life;
            }
            it = responses.insert(url, entry);
        }
        if (it->expires <= now) {
            if (!waiting.contains(url)) {
                if (file.isEmpty()) queue.prepend(url);
                else queue.enqueue(url);
            }
            waiting[url].insert(file);
            if (!active && !timer.isActive()) timer.start(0);
        }
        return *it;
    }
    QString image(const QString &url, const QString &file) {
        const QUrl link(url);
        if (link.scheme() != "https" || link.host() != "static.tvmaze.com" ||
            !link.userInfo().isEmpty() || link.port(443) != 443) return {};
        return load(url, file, 30 * day, true).image;
    }
    void dispatch() {
        if (queue.isEmpty() || active) return;
        const QString url = queue.dequeue();
        QNetworkRequest req{QUrl(url)};
        req.setTransferTimeout(12000);
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        req.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
        req.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
        req.setRawHeader("User-Agent", "Player (https://github.com/406labs/player)");
        QFile etag(body(url) + ".etag");
        if (QFileInfo::exists(body(url)) && etag.open(QIODevice::ReadOnly)) req.setRawHeader("If-None-Match", etag.read(512));
        active = network->get(req);
        QObject::connect(active, &QNetworkReply::readyRead, owner, [this] {
            if (active->bytesAvailable() > maxBody) active->abort();
        });
        QObject::connect(active, &QNetworkReply::finished, owner, [this, url] {
            auto *reply = active;
            active = nullptr;
            reply->deleteLater();
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            // One request per 600 ms stays under the 20 requests / 10 seconds budget.
            int delay = 600;
            if (status == 429) {
                const int seconds = reply->rawHeader("Retry-After").toInt();
                delay = 1000 * qBound(1, seconds > 0 ? seconds : 2, 30);
                if (++retries[url] < 3) {
                    queue.prepend(url);
                    timer.start(delay);
                    return;
                }
            }
            retries.remove(url);
            timer.start(delay);
            auto &entry = responses[url];
            const auto now = QDateTime::currentSecsSinceEpoch();
            const bool image = QUrl(url).host() == "static.tvmaze.com";
            const int ttl = image ? 30 * day : url.endsWith("/cast") ? 14 * day :
                            url.contains("/episodes?") ? day / 2 : day;
            const auto path = body(url);
            entry.expires = now + 60; // Stale data remains usable offline.
            if (status == 404) {
                entry = {QJsonDocument(QJsonArray()), {}, now + day};
                QFile::remove(path + ".etag");
                // Remember on disk that a show lacks this episode. Telling apart shows that share
                // a name would otherwise ask every one of them again before a card loads on each launch.
                if (!missing(url) || !cache.mkpath(".") || !write(path, "[]")) QFile::remove(path);
            } else if (status == 304) {
                QFile existing(path);
                if (existing.open(QIODevice::ReadWrite)) existing.setFileTime(QDateTime::currentDateTimeUtc(), QFile::FileModificationTime);
                entry.expires = now + ttl;
            } else if (status == 200 && reply->error() == QNetworkReply::NoError && reply->bytesAvailable() <= maxBody) {
                auto bytes = reply->readAll();
                const auto data = image ? QJsonDocument() : QJsonDocument::fromJson(bytes);
                const bool valid = image ? (bytes.startsWith("\xff\xd8\xff") || bytes.startsWith("\x89PNG\r\n\x1a\n"))
                                         : !data.isNull();
                if (valid) {
                    entry.data = data;
                    entry.expires = now + ttl;
                    if (cache.mkpath(".") && write(path, bytes)) {
                        if (image) entry.image = picture(path);
                        const auto tag = reply->rawHeader("ETag");
                        if (!tag.isEmpty()) write(path + ".etag", tag);
                        else QFile::remove(path + ".etag");
                        prune(false);
                        emit owner->cacheChanged();
                    }
                }
            }
            const auto targets = waiting.take(url);
            for (const auto &file : targets) {
                if (file.isEmpty()) {
                    if (!query.isEmpty() && url == searchUrl(query)) finishSearch();
                } else hydrate(file);
            }
            notify();
        });
    }
    void finishSearch() {
        results.clear();
        error.clear();
        const auto url = searchUrl(query);
        const auto data = load(url, {}, day).data;
        searching = waiting.contains(url);
        for (const QJsonValue value : data.array()) {
            const auto show = value["show"].toObject();
            if (show["id"].toInt() > 0) results.append(brief(show));
        }
        if (!searching && data.isNull()) error = TVmaze::tr("TVmaze is unavailable. Try searching again later.");
        emit owner->searchChanged();
    }
    QStringList loadAliases(int id, const QString &file) {
        QStringList names;
        for (const QJsonValue alias : load(shows(id) + "/akas", file, 7 * day).data.array())
            names << alias["name"].toString();
        aliases[id] = names;
        return names;
    }
    QJsonObject match(const QString &file) {
        const int pinned = overrides.value(scope(file)).toInt();
        if (pinned > 0) return load(shows(pinned), file, 3 * day).data.object();
        const auto title = owner->suggestedTitle(file);
        const auto wanted = normalized(title);
        if (wanted.isEmpty()) return {};
        const auto found = load(searchUrl(title), file, day).data.array();
        QList<QJsonObject> matches;
        for (const QJsonValue row : found) {
            auto show = row["show"].toObject();
            if (show["id"].toInt() > 0 && normalized(show["name"].toString()) == wanted) matches << show;
        }
        if (matches.isEmpty() && on("aliases")) {
            bool pending = false;
            for (int i = 0; i < std::min<int>(3, found.size()); ++i) {
                const auto show = found[i]["show"].toObject();
                const int id = show["id"].toInt();
                if (id <= 0) continue;
                const auto names = loadAliases(id, file);
                if (waiting.contains(shows(id) + "/akas") && names.isEmpty()) pending = true;
                for (const auto &name : names)
                    if (normalized(name) == wanted) { matches << show; break; }
            }
            if (pending) return {};
        }
        // Never silently pick the first remake. Require exactly one known episode match.
        if (matches.size() > 1) {
            const auto parsed = TVmaze::parse(file);
            if (parsed.isEmpty()) return {};
            QJsonObject chosen;
            bool pending = false;
            for (const auto &candidate : matches) {
                const QString url = shows(candidate["id"].toInt()) +
                    QString("/episodebynumber?season=%1&number=%2").arg(parsed["season"].toInt()).arg(parsed["episode"].toInt());
                const auto episode = load(url, file, 7 * day).data;
                if (episode.isNull()) pending = true;
                if (!episode.isObject()) continue;
                if (!chosen.isEmpty()) return {};
                chosen = candidate;
            }
            return pending ? QJsonObject{} : chosen;
        }
        return matches.isEmpty() ? QJsonObject{} : matches.first();
    }

    void prepare(const QString &file, int purpose) {
        if (file.isEmpty()) return;
        if (purposes.value(file) & purpose) return;
        purposes[file] |= purpose;
        hydrate(file);
        if (matched.contains(file)) notify();
    }
    void hydrate(const QString &file) {
        const int use = purposes.value(file);
        if (!use) return;
        const auto show = match(file);
        const auto id = show["id"].toInt();
        if (id <= 0) { matched.remove(file); return; }
        matched[file] = show;
        if (use & (History | Navigation)) {
            const bool needsEpisodes = (use & Navigation) || on("episodeDetails") || on("stills") || on("progress") || on("missing") || on("order");
            if (needsEpisodes) {
                const auto data = load(shows(id) + "/episodes?specials=1", file, day / 2).data;
                if (data.isArray() && !catalogs.contains(id)) catalogs.insert(id, Catalog(show["name"].toString(), data.array()));
            }
        }
        if ((use & Subtitles) && on("aliases")) loadAliases(id, file);
        if (!(use & History)) return;
        if (on("posters")) {
            const auto original = on("highResolution") ? show["image"]["original"].toString() : QString();
            if (image(original, file).isEmpty() && !waiting.contains(original)) image(show["image"]["medium"].toString(), file);
        }
        if (on("stills") && catalogs.contains(id)) {
            auto &catalog = catalogs[id];
            const auto refs = catalog.refs(file);
            if (!refs.isEmpty()) image(catalog.episodes.value(refs.first()).value("image")["medium"].toString(), file);
        }
        if (on("details") && on("cast")) {
            const auto cast = load(shows(id) + "/cast", file, 14 * day).data.array();
            for (int i = 0; i < std::min<int>(cast.size(),12); ++i)
                image(cast[i]["person"]["image"]["medium"].toString(), file);
        }
    }
};

TVmaze::TVmaze(QString cacheDirectory, QNetworkAccessManager *transport) {
    if (cacheDirectory.isEmpty()) {
        const auto base = QCoreApplication::arguments().contains("--headless")
            ? QFileInfo(QSettings().fileName()).absolutePath() : QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
        cacheDirectory = base + "/tvmaze";
    }
    state = std::make_unique<State>(this, cacheDirectory, transport);
}
TVmaze::~TVmaze() = default;
QString TVmaze::cacheDirectory() const { return state->cache.path(); }
QVariantMap TVmaze::options() const { return state->options; }
bool TVmaze::enabled() const { return state->cards() || state->on("order") || state->on("hints"); }
bool TVmaze::needsProgress() const { return state->on("progress"); }
int TVmaze::revision() const { return state->revision; }
QString TVmaze::cacheSize() const {
    qint64 total = 0;
    for (const auto &file : state->cache.entryInfoList(QDir::Files)) total += file.size();
    return QLocale().formattedDataSize(total);
}
QVariantList TVmaze::results() const { return state->results; }
bool TVmaze::searching() const { return state->searching; }
QString TVmaze::searchError() const { return state->error; }

void TVmaze::setOption(const QString &name, bool value) {
    if (!state->options.contains(name) || state->on(name) == value) return;
    state->options[name] = value;
    state->settings.setValue("options", state->options);
    state->reset();
}

void TVmaze::disable() {
    for (auto &option : state->options) option = false;
    state->settings.remove("options");
    state->reset();
}

void TVmaze::clearCache(bool resetMatches) {
    if (resetMatches) {
        state->overrides.clear();
        state->settings.remove("overrides");
    }
    state->responses.clear();
    state->prune(true);
    state->reset();
    emit cacheChanged();
}

void TVmaze::search(const QString &term) {
    state->query = term.simplified().left(200);
    if (!enabled() || state->query.isEmpty()) {
        state->query.clear();
        state->results.clear();
        state->searching = false;
        state->error.clear();
        emit searchChanged();
        return;
    }
    state->finishSearch();
}

void TVmaze::selection(const QString &file, int id) {
    if (!enabled() || file.isEmpty() || id < 0) return;
    const auto scope = state->scope(file);
    if (id) state->overrides[scope] = id;
    else state->overrides.remove(scope);
    state->settings.setValue("overrides", state->overrides);
    for (const auto &path : state->purposes.keys())
        if (state->scope(path) == scope) state->hydrate(path);
    state->notify();
}

void TVmaze::request(const QString &file) {
    if (state->cards()) state->prepare(file, State::History);
    else prepareOrder(file);
}
void TVmaze::prepareOrder(const QString &file) {
    if (state->on("order")) state->prepare(file, State::Navigation);
}
void TVmaze::prepareHints(const QString &file) {
    if (state->on("hints")) state->prepare(file, State::Subtitles);
}

QVariantMap TVmaze::hints(const QString &file) const {
    const auto show = state->matched.value(file);
    if (!state->on("hints") || show.isEmpty()) return {};
    auto result = parse(file);
    result["sourceTitle"] = suggestedTitle(file);
    result["name"] = show["name"].toString();
    const auto imdb = show["externals"]["imdb"].toString();
    static const QRegularExpression pattern(R"(^tt\d+$)");
    if (pattern.match(imdb).hasMatch()) result["imdb"] = imdb.mid(2);
    result["alternateTitles"] = state->aliases.value(show["id"].toInt());
    return result;
}

QVariantMap TVmaze::metadata(const QString &file, const QStringList &files, const QStringList &finished) const {
    const auto show = state->matched.value(file);
    if (!state->cards() || show.isEmpty()) return {};
    const int id = show["id"].toInt();
    auto result = brief(show);
    result["manual"] = state->overrides.contains(state->scope(file));
    result["details"] = state->on("details");
    auto image = [this](const QJsonValue &entry, bool original = false) {
        if (original) {
            auto poster = state->responses.value(entry["original"].toString()).image;
            if (!poster.isEmpty()) return poster;
        }
        return state->responses.value(entry["medium"].toString()).image;
    };
    if (state->on("posters")) result["poster"] = image(show["image"], state->on("highResolution"));
    if (state->on("details")) {
        result["summary"] = summary(show);
        result["genres"] = show["genres"].toVariant().toStringList().join(", ");
        result["status"] = show["status"].toString();
        result["rating"] = show["rating"]["average"].toVariant().toString();
        if (state->on("cast")) {
            const auto members = state->responses.value(shows(id) + "/cast").data.array();
            QVariantList cast;
            for (const QJsonValue member : members) {
                const auto person = member["person"];
                if (person["name"].toString().isEmpty()) continue;
                cast.append(QVariantMap{{"name", person["name"].toString()}, {"role", member["character"]["name"].toString()},
                    {"url", publicLink(person["url"].toString())}, {"photo", image(person["image"])}});
                if (cast.size() == 12) break;
            }
            result["cast"] = cast;
        }
    }
    auto catalog = state->catalogs.constFind(id);
    if (catalog != state->catalogs.cend()) {
        const auto refs = catalog->refs(file);
        if (!refs.isEmpty()) {
            const auto ref = refs.first();
            const auto episode = catalog->episodes.value(ref);
            if (state->on("episodeDetails")) {
                result["episodeLabel"] = tr("Season %1 · Episode %2").arg(ref.first).arg(ref.second);
                result["episodeTitle"] = episode["name"].toString();
                result["episodeSummary"] = summary(episode);
            }
            if (state->on("stills")) result["still"] = image(episode["image"]);
        }
        if (state->on("missing") || needsProgress())
            catalog->progress(result, files, finished, state->on("missing"), needsProgress());
    }
    return result;
}

int TVmaze::later(const QString &file, const QStringList &files) const {
    const int current = files.indexOf(QFileInfo(file).fileName());
    if (current < 0) return 0;
    const int byName = int(files.size()) - current - 1;
    if (!state->on("order")) return byName;
    auto catalog = state->catalogs.constFind(state->matched.value(file)["id"].toInt());
    if (catalog == state->catalogs.cend()) return byName;
    const auto here = catalog->refs(files[current]);
    if (here.isEmpty()) return byName;
    return int(std::count_if(files.cbegin(), files.cend(), [&](const QString &name) {
        const auto refs = catalog->refs(name);
        return !refs.isEmpty() && refs.first() > here.last();
    }));
}
int TVmaze::adjacent(const QString &file, const QStringList &files, int direction) const {
    if (direction != 1 && direction != -1) return -1;
    const int current = files.indexOf(QFileInfo(file).fileName());
    if (current < 0) return -1;
    const int neighbor = current + direction;
    const int fallback = neighbor < 0 || neighbor >= files.size() ? -1 : neighbor;
    if (!state->on("order")) return fallback;
    const int id = state->matched.value(file)["id"].toInt();
    auto catalog = state->catalogs.constFind(id);
    if (catalog == state->catalogs.cend()) return fallback;
    const auto here = catalog->refs(files[current]);
    if (here.isEmpty()) return fallback;
    int best = -1;
    Ref closest;
    for (int i = 0; i < files.size(); ++i) {
        const auto refs = catalog->refs(files[i]);
        if (refs.isEmpty()) continue;
        if (direction > 0 ? refs.first() > here.last() && (best < 0 || refs.first() < closest)
                          : refs.last() < here.first() && (best < 0 || refs.last() > closest)) {
            best = i;
            closest = direction > 0 ? refs.first() : refs.last();
        }
    }
    if (best < 0 && fallback >= 0 && catalog->refs(files[fallback]).isEmpty()) return fallback;
    return best;
}
