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
#include <QTimer>
#include <QtConcurrentRun>
#include <utility>
#ifdef Q_OS_MACOS
#include <CoreFoundation/CoreFoundation.h>
#endif
#include <optional>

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
#ifdef Q_OS_LINUX
        secretToolAvailable = SubtitleStore::secretToolAvailable;
#endif
        readCredential = SubtitleStore::load;
        writeCredential = SubtitleStore::save;
        network = new QNetworkAccessManager(this);
        cacheDirectory = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/Subtitles";
    }
    settings.beginGroup("openSubtitles");
#ifdef Q_OS_MACOS
    if (!headless) {
        const auto domain = CFSTR("com.406labs.player");
        if (!settings.contains("language")) {
            if (auto value = CFPreferencesCopyAppValue(CFSTR("openSubtitlesLanguage"), domain)) {
                if (CFGetTypeID(value) == CFStringGetTypeID())
                    settings.setValue("language", QString::fromCFString(static_cast<CFStringRef>(value)));
                CFRelease(value);
            }
        }
        if (!settings.contains("saveBesideMedia")) {
            Boolean valid = false;
            const bool beside = CFPreferencesGetAppBooleanValue(CFSTR("openSubtitlesSaveBesideMedia"), domain, &valid);
            if (valid) settings.setValue("saveBesideMedia", beside);
        }
    }
#endif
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

QString OpenSubtitles::rememberLabel() const {
#if defined(Q_OS_MACOS)
    return tr("Remember password in Keychain");
#elif defined(Q_OS_WIN)
    return tr("Remember password in Windows Credential Manager");
#else
    return tr("Remember password in the system keyring");
#endif
}

QString OpenSubtitles::storageWarning() const {
    if (!missingSecretTool) return {};
    return tr("Player needs libsecret-tools to save your API key and password. "
              "Run “sudo apt install libsecret-tools”, then reopen OpenSubtitles settings.");
}

QString OpenSubtitles::storageWarningOr(const QString &message) const {
    return missingSecretTool ? storageWarning() : message;
}

QString OpenSubtitles::suggestion() const {
    return QFileInfo(mediaPath()).completeBaseName().replace('.', ' ').replace('_', ' ');
}

QStringList OpenSubtitles::languages() const {
    return {tr("English"), tr("Spanish"), tr("French"), tr("German"), tr("Italian"),
            tr("Portuguese (Brazil)"), tr("Portuguese (Portugal)"), tr("Arabic"), tr("Japanese"),
            tr("Korean"), tr("Chinese (simplified)"), tr("Chinese (traditional)"), tr("Dutch"),
            tr("Polish"), tr("Russian"), tr("Turkish")};
}

void OpenSubtitles::begin(Operation op, const QString &message, bool error) {
    if (operation == Search || operation == Download || op == Search || op == Download) {
        searchMessage = message;
        searchErrorTitle = error ? (operation == Download ? tr("Download failed") : tr("Search failed")) : QString();
    } else {
        settingsMessage = message;
        settingsError = error;
        keyError = error && operation == CheckingKey;
    }
    operation = op;
    emit changed();
}

void OpenSubtitles::finish(const QString &message) { begin(Idle, message); }
void OpenSubtitles::fail(const QString &message) { begin(Idle, message, true); }

void OpenSubtitles::checkStore() {
    const bool missing = secretToolAvailable && !secretToolAvailable();
    if (missing == missingSecretTool) return;
    missingSecretTool = missing;
    emit changed();
}

void OpenSubtitles::initialize() {
    if (busy()) return;
    const bool wasMissing = missingSecretTool;
    checkStore();
    // Retry the session's key once when the user installs the helper while Player is open.
    if (wasMissing && !missingSecretTool && temporary()) {
        persist(credentials, {});
        return;
    }
    if (initialized) return;
    initialized = true;
    if (headless) return;
    persisted = settings.value("credentialStored").toBool();
    // An explicit removal in Qt suppresses the fallback on subsequent launches.
#ifdef Q_OS_MACOS
    if (!persisted && settings.contains("credentialStored")) return;
#else
    if (!persisted) return;
    if (missingSecretTool) {
        initialized = false;
        fail(storageWarning());
        return;
    }
#endif
    begin(Credentials, tr("Reading saved credentials…"));
    inBackground(this, [local = persisted, read = readCredential]() -> std::optional<QJsonObject> {
        QByteArray data;
#ifdef Q_OS_MACOS
        if (!local) {
            if (!SubtitleStore::loadPlayer(data)) return std::nullopt;
            if (data.isEmpty()) return QJsonObject{};
            return SubtitleData::playerCredentials(QJsonDocument::fromJson(data).object());
        }
#endif
        if (!local || !read(data)) return std::nullopt;
        return QJsonDocument::fromJson(data).object();
    }, [this](const std::optional<QJsonObject> &value) {
        if (value && value->isEmpty() && !persisted) { finish({}); return; }
        if (!value || !headerValue(value->value("key").toString())) {
            initialized = false;
            checkStore();
            fail(storageWarningOr(tr("Could not read saved credentials. Unlock the system credential store and reopen this page.")));
            return;
        }
        credentials = *value;
        remembered = !credentials.take("password").toString().isEmpty();
        persisted = true;
        finish({});
    });
}

void OpenSubtitles::persist(const QJsonObject &value, const QString &message, bool rejected, Retry retry) {
    auto session = value;
    const bool remember = !session.take("password").toString().isEmpty();
    const auto apply = [this, session, remember, message, rejected, retry, op = operation, id = generation](bool saved) {
        if (!saved && !missingSecretTool) checkStore();
        if (!saved && persisted && !rejected) {
            if (retry && id == generation) {
                searchErrorTitle = tr("Couldn’t save the new session");
                searchMessage = storageWarningOr(tr("Unlock the credential store and try again."));
            }
            fail(storageWarningOr(tr("Could not update the system credential store. Unlock it and try again.")));
            return;
        }
        credentials = session;
        remembered = saved && remember;
        if (!needsSignIn()) { searchMessage.clear(); searchErrorTitle.clear(); }
        initialized = true;
        if (saved) {
            persisted = configured();
            settings.setValue("credentialStored", persisted);
        }
        if (retry && id == generation) {
            begin(op, op == Search ? tr("Searching OpenSubtitles…") : tr("Downloading subtitles…"));
            retry();
            return;
        }
        if (rejected && persisted && !saved)
            fail(missingSecretTool ? tr("The login was rejected. %1").arg(storageWarning())
                                   : tr("The login was rejected. Unlock the credential store and sign in again."));
        else if (!saved && remember) {
            searchErrorTitle = tr("Password not saved");
            searchMessage = missingSecretTool ? tr("Signed in for this session only. %1").arg(storageWarning())
                : tr("Signed in for this session only. Unlock the credential store to save your password.");
            fail(searchMessage);
        } else if (rejected)
            fail(message);
        else
            finish(message);
        emit credentialsSaved();
    };
    begin(Credentials, {});
    if (missingSecretTool) checkStore();
    if (missingSecretTool || !writeCredential || (!persisted && value.isEmpty())) {
        apply(false);
        return;
    }
    const auto bytes = value.isEmpty() ? QByteArray() : QJsonDocument(value).toJson(QJsonDocument::Compact);
    inBackground(this, [bytes, write = writeCredential] { return write(bytes); }, apply);
}

void OpenSubtitles::saveKey(const QString &input) {
    if (busy()) return;
    const QString key = input.trimmed();
    begin(CheckingKey, {});
    if (!headerValue(key)) { fail(tr("Enter a valid API key without spaces.")); return; }
    // The formats list is public. A fixed feature lookup requires the candidate key
    // without using the current session, sending media details or requesting a download.
    QNetworkRequest req(QUrl("https://api.opensubtitles.com/api/v1/features?query=player"));
    req.setRawHeader("Api-Key", key.toLatin1());
    req.setRawHeader("Accept", "application/json");
    req.setTransferTimeout(15000);
    send(req, {}, [this, key](QNetworkReply *reply) {
        const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (code == 401 || code == 403) {
            fail(tr("OpenSubtitles rejected this API key. Check the key and try again."));
            return;
        }
        if (code != 200 || reply->error() != QNetworkReply::NoError ||
            !QJsonDocument::fromJson(reply->readAll()).object()["data"].isArray()) {
            fail(code == 429 ? tr("Too many requests to verify the API key. Wait a moment and try again.")
                             : tr("Couldn’t verify the API key with OpenSubtitles. Try again later."));
            return;
        }
        const bool unchanged = key == credentials["key"].toString();
        if (unchanged && persisted) {
            finish({});
            emit credentialsSaved();
            return;
        }
        persist(unchanged ? credentials : QJsonObject{{"key", key}}, {});
    });
}

void OpenSubtitles::cancelKeyCheck() {
    if (checkingKey()) abortRequest();
    else if (!keyError) return;
    finish({});
}

void OpenSubtitles::removeKey() {
    if (!busy()) persist({}, tr("API key removed."));
}

void OpenSubtitles::signOut() {
    if (!busy() && configured()) persist({{"key", credentials["key"]}}, tr("Downloads now use the anonymous allowance."));
}

void OpenSubtitles::forgetPassword() {
    if (!busy() && remembered) persist(credentials, tr("Saved password removed."));
}

void OpenSubtitles::signIn(const QString &username, const QString &password, bool remember) {
    const auto name = username.trimmed();
    if (busy() || !configured() || name.isEmpty() || password.isEmpty()) return;
    begin(Login, tr("Signing in…"));
    login(name, password, remember);
}

void OpenSubtitles::login(const QString &name, const QString &password, bool remember, Retry retry) {
    lastLogin.start();
    request("login", {{"username", name}, {"password", password}},
            [this, name, secret = remember ? password : QString(), retry](const QByteArray &data) {
        const auto json = QJsonDocument::fromJson(data).object();
        const auto token = json["token"].toString();
        const auto host = json["base_url"].toString("api.opensubtitles.com");
        if (!headerValue(token) || !SubtitleData::apiHost(host)) {
            fail(tr("OpenSubtitles returned an invalid login response."));
            return;
        }
        QJsonObject session{{"key", credentials["key"]}, {"username", name}, {"token", token}, {"host", host}};
        if (!secret.isEmpty()) session.insert("password", secret);
        persist(session, {}, false, retry);
    });
}

void OpenSubtitles::rejectSession() {
    persist({{"key", credentials["key"]}, {"username", credentials["username"]}},
            tr("OpenSubtitles rejected your session. Sign in again."), true);
}

void OpenSubtitles::renew(Retry retry) {
    // Keep the original operation cancellable through the store read, login and replay.
    begin(operation, tr("Signing in again…"));
    const auto id = generation;
    const auto delay = lastLogin.isValid() ? qMax<qint64>(0, 1000 - lastLogin.elapsed()) : 0;
    QTimer::singleShot(int(delay), Qt::PreciseTimer, this, [this, id, retry] {
        if (id != generation) return;
        inBackground(this, [read = readCredential, session = credentials] {
            QByteArray bytes;
            if (!read || !read(bytes)) return QString();
            auto stored = QJsonDocument::fromJson(bytes).object();
            const auto password = stored.take("password").toString();
            return stored == session ? password : QString();
        }, [this, id, retry](const QString &password) {
            if (id != generation) return;
            if (password.isEmpty()) {
                checkStore();
                fail(storageWarningOr(tr("Could not read the saved password. Unlock the credential store or sign in again in Settings.")));
                return;
            }
            login(username(), password, true, retry);
        });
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
    else ++generation; // Suppress replay if the refreshed token is still being saved.
    rows.clear();
    page = pages = 0;
    lastSearch = {};
    searchMessage.clear();
    searchErrorTitle.clear();
    emit changed();
}

void OpenSubtitles::send(QNetworkRequest req, const QJsonObject &body, std::function<void(QNetworkReply *)> done) {
    if (!network) { fail(tr("Network disabled in headless mode.")); return; }
    req.setRawHeader("User-Agent", "Player v1.0");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    req.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    auto *reply = body.isEmpty() ? network->get(req) : network->post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));
    active = reply;
    reply->setReadBufferSize(SubtitleData::MaxBytes + 1);
    connect(reply, &QNetworkReply::readyRead, reply, [reply] {
        if (reply->bytesAvailable() > SubtitleData::MaxBytes) reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, done] {
        reply->deleteLater();
        if (reply != active) return;
        active = nullptr;
        if (reply->bytesAvailable() > SubtitleData::MaxBytes) {
            fail(tr("OpenSubtitles response exceeded the size limit."));
            return;
        }
        done(reply);
    });
}

void OpenSubtitles::request(const QString &endpoint, const QJsonObject &body, Response done,
                            const QByteArray &query, const QUrl &file, bool retried, bool redirected) {
    const bool api = file.isEmpty();
    const bool loggingIn = endpoint == "login";
    const bool account = api && !loggingIn && signedIn();
    QNetworkRequest req;
    req.setTransferTimeout(30000);
    if (api) {
        const QString host = account ? credentials["host"].toString() : "api.opensubtitles.com";
        if (!SubtitleData::apiHost(host) || (account && !headerValue(credentials["token"].toString()))) {
            fail(tr("Invalid OpenSubtitles session. Sign in again."));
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
        if (!SubtitleData::downloadUrl(file)) { fail(tr("Invalid subtitle download address.")); return; }
        req.setUrl(file);
    }
    Retry retry;
    if (account && remembered && !retried) {
        retry = [this, endpoint, body, done, query, redirected] { request(endpoint, body, done, query, {}, true, redirected); };
    }
    send(req, body, [this, account, api, loggingIn, retry, done, search = endpoint == "subtitles",
                     retried, redirected, url = req.url()](QNetworkReply *reply) {
        const auto data = reply->readAll();
        const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (code >= 200 && code < 300 && reply->error() == QNetworkReply::NoError) {
            done(data);
        } else if (code >= 300 && code < 400) {
            // Only accept a rewritten query on the same HTTPS search endpoint.
            // Never replay a login or download POST, or forward secrets to a new host.
            const auto target = url.resolved(reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl());
            const auto canonical = target.query(QUrl::FullyEncoded).toLatin1();
            const bool moved = code == 301 || code == 302 || code == 303 || code == 307 || code == 308;
            if (search && moved && !redirected && !canonical.isEmpty() && !target.hasFragment() &&
                target.adjusted(QUrl::RemoveQuery) == url.adjusted(QUrl::RemoveQuery) && target != url) {
                request("subtitles", {}, done, canonical, {}, retried, true);
            } else if (redirected || target == url) {
                fail(tr("Player stopped a repeated OpenSubtitles redirect (HTTP %1).").arg(code));
            } else {
                fail(tr("Player blocked a redirect to an unexpected address (HTTP %1).").arg(code));
            }
        } else if (code == 0) {
            fail(tr("Could not connect to OpenSubtitles. Check your connection and try again."));
        } else if (!api) {
            fail(tr("Could not download the subtitle file. Try again."));
        } else if (loggingIn && operation != Login && (code == 401 || code == 403)) {
            rejectSession();
        } else if (code == 401 && loggingIn) {
            fail(tr("Sign-in failed. Check your username, password and API key."));
        } else if (code == 401 && account) {
            if (retry) renew(retry);
            else rejectSession();
        } else if (code == 401 || code == 403) {
            fail(tr("Access denied. Check your API key in OpenSubtitles settings."));
        } else if (code == 406) {
            const auto reset = QJsonDocument::fromJson(data).object()["reset_time"].toString();
            fail(reset.isEmpty() ? tr("Download allowance exhausted. Try again after the daily reset.")
                                   : tr("Download allowance exhausted. Resets in %1.").arg(reset));
        } else if (code == 429) {
            fail(tr("Too many requests. Wait a moment before trying again."));
        } else {
            fail((code >= 500 ? tr("OpenSubtitles is unavailable (HTTP %1). Try again later.")
                              : tr("OpenSubtitles declined the request (HTTP %1).")).arg(code));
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
    if (query.isEmpty()) { fail(tr("Enter a movie or episode title to search.")); return; }
    request("subtitles", {}, [this, number](const QByteArray &data) {
        const auto response = QJsonDocument::fromJson(data).object();
        if (!response["data"].isArray()) { fail(tr("Invalid search response.")); return; }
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
        if (!SubtitleData::downloadUrl(url)) { fail(tr("Invalid subtitle download address.")); return; }
        QString notice = tr("Subtitles downloaded");
        if (response["remaining"].isDouble()) {
            notice = tr("%1 subtitle downloads remaining").arg(response["remaining"].toInt());
            const auto reset = response["reset_time"].toString();
            if (!reset.isEmpty()) notice += tr(" · Resets in %1").arg(reset);
        }
        request({}, {}, [this, row, path, notice](const QByteArray &bytes) {
            if (!SubtitleData::validSubtitle(bytes)) { fail(tr("The download contained no readable subtitles.")); return; }
            if (!SubtitleData::saveCache(path, bytes)) { fail(tr("Could not save the local subtitle copy.")); return; }
            attach(row, path, bytes, notice);
        }, {}, url);
    });
}

void OpenSubtitles::attach(const QVariantMap &row, const QString &path, const QByteArray &data, const QString &notice) {
    const auto load = [this, notice, id = generation](const QString &file) {
        if (id != generation || !player.loaded) return;
        if (file.isEmpty()) {
            fail(tr("Could not save beside the media file. Disable that option and retry to use the cached copy."));
            return;
        }
        if (!player.addSubtitles(file)) { fail(tr("The player could not load these subtitles.")); return; }
        finish({});
        emit player.indicatorRequested("cc", notice, -1);
        emit attached();
    };
    if (!saveBesideMedia) { load(path); return; }
    inBackground(this, [media = mediaPath(), row, data] {
        return SubtitleData::saveBeside(media, row["language"].toString(), row["id"].toInt(), data);
    }, load);
}
