#include "OpenSubtitles.h"
#include "OpenSubtitlesStore.h"
#include "Playback.h"
#include <QDir>
#include <QFile>
#include <QFutureWatcher>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QtConcurrentRun>
#include <utility>

namespace {
const QStringList codes{"en","es","fr","de","it","pt-br","pt-pt","ar","ja","ko","zh-cn","zh-tw","nl","pl","ru","tr"};

// Keep password prompts, OS secret stores and media reads off the playback thread.
template<class Work, class Done>
void inBackground(QObject *owner, Work work, Done done) {
    auto *watcher = new QFutureWatcher<decltype(work())>(owner);
    QObject::connect(watcher, &QFutureWatcherBase::finished, owner, [watcher, done] {
        watcher->deleteLater();
        done(watcher->result());
    });
    watcher->setFuture(QtConcurrent::run(work));
}

bool headerValue(const QString &text) {
    static const QRegularExpression safe(R"(\A[!-~]{1,4096}\z)");
    return safe.match(text).hasMatch();
}
}

OpenSubtitles::OpenSubtitles(Playback &player, bool headless) : player(player), headless(headless) {
    if (!headless) {
        network = new QNetworkAccessManager(this);
        cacheDirectory = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/Subtitles";
    }
    settings.beginGroup("openSubtitles");
    language = qMax(0, int(codes.indexOf(settings.value("language", "en").toString())));
    saveBesideMedia = settings.value("saveBesideMedia", false).toBool();
    connect(this, &OpenSubtitles::languageChanged, this, [this] {
        settings.setValue("language", codes.value(language, "en"));
    });
    connect(this, &OpenSubtitles::optionsChanged, this, [this] {
        settings.setValue("saveBesideMedia", saveBesideMedia);
    });
    connect(&player, &Playback::mediaChanging, this, [this] {
        cancel();
        emit mediaChanged();
    });
    connect(&player, &Playback::mediaReady, this, &OpenSubtitles::changed);
}

QString OpenSubtitles::mediaPath() const { return player.loaded ? player.mediaPath() : QString(); }

QString OpenSubtitles::suggestion() const {
    return QFileInfo(mediaPath()).completeBaseName().replace('.', ' ').replace('_', ' ');
}

QStringList OpenSubtitles::languages() const {
    return {tr("English"), tr("Spanish"), tr("French"), tr("German"), tr("Italian"),
            tr("Portuguese (Brazil)"), tr("Portuguese (Portugal)"), tr("Arabic"), tr("Japanese"),
            tr("Korean"), tr("Chinese (simplified)"), tr("Chinese (traditional)"), tr("Dutch"),
            tr("Polish"), tr("Russian"), tr("Turkish")};
}

void OpenSubtitles::begin(Operation op, const QString &message) {
    if (operation == Search || operation == Download || op == Search || op == Download)
        searchMessage = message;
    else
        settingsMessage = message;
    operation = op;
    emit changed();
}

void OpenSubtitles::finish(const QString &message) { begin(Idle, message); }

void OpenSubtitles::initialize() {
    if (initialized) return;
    initialized = true;
    persisted = !headless && settings.value("credentialStored").toBool();
    if (!persisted) return;
    begin(Credentials, tr("Reading saved credentials…"));
    inBackground(this, [] {
        QByteArray data;
        return SubtitleStore::load(data) ? QJsonDocument::fromJson(data).object() : QJsonObject();
    }, [this](const QJsonObject &value) {
        if (!headerValue(value["key"].toString())) {
            initialized = false;
            finish(tr("Could not read saved credentials. Unlock the system credential store and reopen this page."));
            return;
        }
        credentials = value;
        finish({});
    });
}

void OpenSubtitles::persist(const QJsonObject &value, const QString &message, bool rejected) {
    const auto apply = [this, value, message, rejected](bool saved) {
        if (!saved && persisted && !rejected) {
            finish(tr("Could not update the system credential store. Unlock it and try again."));
            return;
        }
        credentials = value;
        initialized = true;
        if (saved) {
            persisted = configured();
            settings.setValue("credentialStored", persisted);
        }
        if (rejected && persisted && !saved)
            finish(tr("The login was rejected. Unlock the credential store and sign in again."));
        else
            finish(message);
        emit credentialsSaved();
    };
    begin(Credentials, {});
    if (headless || (!persisted && value.isEmpty())) {
        apply(false);
        return;
    }
    const auto bytes = value.isEmpty() ? QByteArray() : QJsonDocument(value).toJson(QJsonDocument::Compact);
    inBackground(this, [bytes] { return SubtitleStore::save(bytes); }, apply);
}

void OpenSubtitles::saveKey(const QString &input) {
    if (busy()) return;
    const QString key = input.trimmed();
    if (!headerValue(key)) { finish(tr("Enter a valid API key without spaces.")); return; }
    persist(key == credentials["key"].toString() ? credentials : QJsonObject{{"key", key}}, {});
}

void OpenSubtitles::removeKey() {
    if (!busy()) persist({}, tr("API key removed."));
}

void OpenSubtitles::signOut() {
    if (!busy() && configured()) persist({{"key", credentials["key"]}}, tr("Downloads now use the anonymous allowance."));
}

void OpenSubtitles::signIn(const QString &username, const QString &password) {
    const auto name = username.trimmed();
    if (busy() || !configured() || name.isEmpty() || password.isEmpty()) return;
    begin(Login, tr("Signing in…"));
    request("login", {{"username", name}, {"password", password}}, [this, name](const QByteArray &data) {
        const auto json = QJsonDocument::fromJson(data).object();
        const auto token = json["token"].toString();
        const auto host = json["base_url"].toString("api.opensubtitles.com");
        if (!headerValue(token) || !SubtitleData::apiHost(host)) {
            finish(tr("OpenSubtitles returned an invalid login response."));
            return;
        }
        persist({{"key", credentials["key"]}, {"username", name}, {"token", token}, {"host", host}}, {});
    });
}

void OpenSubtitles::abortRequest() {
    ++generation;
    if (auto *reply = std::exchange(active, nullptr)) reply->abort();
    operation = Idle;
}

void OpenSubtitles::cancelLogin() {
    if (operation != Login) return;
    abortRequest();
    finish({});
}

void OpenSubtitles::cancel() {
    if (operation == Search || operation == Download) abortRequest();
    rows.clear();
    page = pages = 0;
    lastSearch = {};
    searchMessage.clear();
    emit changed();
}

void OpenSubtitles::request(const QString &endpoint, const QJsonObject &body, Response done,
                            const QByteArray &query, const QUrl &file) {
    if (!network) { finish(tr("Network disabled in headless mode.")); return; }
    const bool api = file.isEmpty();
    const bool account = api && operation != Login && signedIn();
    QNetworkRequest req;
    req.setRawHeader("User-Agent", "Player v1.0");
    req.setTransferTimeout(30000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    req.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    if (api) {
        const QString host = account ? credentials["host"].toString() : "api.opensubtitles.com";
        if (!SubtitleData::apiHost(host) || (account && !headerValue(credentials["token"].toString()))) {
            finish(tr("Invalid OpenSubtitles session. Sign in again."));
            return;
        }
        QUrl url("https://" + host + "/api/v1/" + endpoint);
        if (!query.isEmpty()) url.setQuery(QString::fromLatin1(query));
        req.setUrl(url);
        req.setRawHeader("Api-Key", credentials["key"].toString().toLatin1());
        req.setRawHeader("Accept", "application/json");
        if (account) req.setRawHeader("Authorization", "Bearer " + credentials["token"].toString().toLatin1());
        if (!body.isEmpty()) req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    } else {
        if (!SubtitleData::downloadUrl(file)) { finish(tr("Invalid subtitle download address.")); return; }
        req.setUrl(file);
    }
    auto *reply = body.isEmpty() ? network->get(req) : network->post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));
    active = reply;
    reply->setReadBufferSize(SubtitleData::MaxBytes + 1);
    connect(reply, &QNetworkReply::readyRead, reply, [reply] {
        if (reply->bytesAvailable() > SubtitleData::MaxBytes) reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, account, api, done] {
        reply->deleteLater();
        if (reply != active) return;
        active = nullptr;
        if (reply->bytesAvailable() > SubtitleData::MaxBytes || reply->error() == QNetworkReply::OperationCanceledError) {
            finish(tr("OpenSubtitles response exceeded the size limit."));
            return;
        }
        const auto data = reply->readAll();
        const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (code >= 200 && code < 300 && reply->error() == QNetworkReply::NoError) {
            done(data);
        } else if (code == 0) {
            finish(tr("Could not connect to OpenSubtitles. Check your connection and try again."));
        } else if (!api) {
            finish(tr("Could not download the subtitle file. Try again."));
        } else if (code == 401 && operation == Login) {
            finish(tr("Sign-in failed. Check your username, password and API key."));
        } else if (code == 401 && account) {
            // Only the active authenticated API request can invalidate the account.
            searchMessage = tr("OpenSubtitles rejected your session. Sign in again in Settings.");
            persist({{"key", credentials["key"]}, {"username", credentials["username"]}}, searchMessage, true);
        } else if (code == 401 || code == 403) {
            finish(tr("Access denied. Check your API key in OpenSubtitles settings."));
        } else if (code == 406) {
            const auto reset = QJsonDocument::fromJson(data).object()["reset_time"].toString();
            finish(reset.isEmpty() ? tr("Download allowance exhausted. Try again after the daily reset.")
                                   : tr("Download allowance exhausted. Resets in %1.").arg(reset));
        } else if (code == 429) {
            finish(tr("Too many requests. Wait a moment before trying again."));
        } else {
            finish(tr("OpenSubtitles request failed (HTTP %1). Try again later.").arg(code));
        }
    });
}

void OpenSubtitles::search(const QString &title, int languageIndex, bool useHash, const QVariantMap &hints) {
    if (busy() || !configured() || needsSignIn() || !player.loaded) return;
    cancel();
    lastSearch = SubtitleData::searchFor(title, codes.value(languageIndex, "en"), hints);
    begin(Search, tr("Searching OpenSubtitles…"));
    if (!useHash) { queryPage(1); return; }
    const QString path = mediaPath();
    inBackground(this, [path] { return SubtitleData::fingerprint(path); }, [this, id = generation](const QString &hash) {
        if (generation != id) return;
        lastSearch.hash = hash;
        queryPage(1);
    });
}

void OpenSubtitles::more() {
    if (busy() || !hasMore() || !configured() || needsSignIn() || !player.loaded) return;
    begin(Search, tr("Searching OpenSubtitles…"));
    queryPage(page + 1);
}

void OpenSubtitles::queryPage(int number) {
    const auto query = lastSearch.query(number);
    if (query.isEmpty()) { finish(tr("Enter a movie or episode title to search.")); return; }
    request("subtitles", {}, [this, number](const QByteArray &data) {
        const auto response = QJsonDocument::fromJson(data).object();
        if (!response["data"].isArray()) { finish(tr("Invalid search response.")); return; }
        rows = lastSearch.results(response, rows);
        page = number;
        pages = response["total_pages"].toInt(1);
        if (rows.isEmpty()) finish(tr("No subtitles found. Edit the title or turn off file matching."));
        else if (rows.size() == 1) finish(tr("1 result. Check that this release matches your video."));
        else finish(tr("%1 results. Choose a release that matches your video.").arg(rows.size()));
    }, query);
}

void OpenSubtitles::download(int index) {
    if (busy() || index < 0 || index >= rows.size() || !player.loaded || needsSignIn() || !configured()) return;
    const auto row = rows.at(index).toMap();
    const int id = row["id"].toInt();
    if (cacheDirectory.isEmpty()) return;
    const auto path = SubtitleData::cacheFile(cacheDirectory, id);
    begin(Download, tr("Downloading subtitles…"));
    QFile cache(path);
    if (!QFileInfo(cache).isSymLink() && cache.open(QIODevice::ReadOnly)) {
        const auto bytes = cache.read(SubtitleData::MaxBytes + 1);
        if (SubtitleData::validSubtitle(bytes)) {
            attach(row, path, bytes, tr("Using cached subtitles"));
            return;
        }
        cache.close();
    }
    request("download", {{"file_id", id}, {"sub_format", "srt"}}, [this, row, path](const QByteArray &info) {
        const auto response = QJsonDocument::fromJson(info).object();
        const QUrl url(response["link"].toString(), QUrl::StrictMode);
        if (!SubtitleData::downloadUrl(url)) { finish(tr("Invalid subtitle download address.")); return; }
        QString notice = tr("Subtitles downloaded");
        if (response["remaining"].isDouble()) {
            notice = tr("%1 subtitle downloads remaining").arg(response["remaining"].toInt());
            const auto reset = response["reset_time"].toString();
            if (!reset.isEmpty()) notice += tr(" · Resets in %1").arg(reset);
        }
        request({}, {}, [this, row, path, notice](const QByteArray &bytes) {
            if (!SubtitleData::validSubtitle(bytes)) { finish(tr("The download contained no readable subtitles.")); return; }
            if (!SubtitleData::saveCache(path, bytes)) { finish(tr("Could not save the local subtitle copy.")); return; }
            attach(row, path, bytes, notice);
        }, {}, url);
    });
}

void OpenSubtitles::attach(const QVariantMap &row, const QString &path, const QByteArray &data, const QString &notice) {
    const auto load = [this, notice, id = generation](const QString &file) {
        if (id != generation || !player.loaded) return;
        if (file.isEmpty()) {
            finish(tr("Could not save beside the media file. Disable that option and retry to use the cached copy."));
            return;
        }
        if (!player.addSubtitles(file)) { finish(tr("The player could not load these subtitles.")); return; }
        finish({});
        emit player.indicatorRequested("cc", notice, -1);
        emit attached();
    };
    if (!saveBesideMedia) { load(path); return; }
    inBackground(this, [media = mediaPath(), row, data] {
        return SubtitleData::saveBeside(media, row["language"].toString(), row["id"].toInt(), data);
    }, load);
}
