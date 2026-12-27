#include "OnlineSubtitles.h"
#include "Playback.h"
#include "SubtitleLanguage.h"
#include "SubtitleStore.h"
#include "Updates.h"
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QStandardPaths>
#include <QTimer>
#include <QtConcurrentRun>
#ifdef Q_OS_MACOS
#include <CoreFoundation/CoreFoundation.h>
#endif

namespace {
// Keep password prompts, OS secret stores and disks off the playback thread.
template<class Work, class Done>
void inBackground(QObject *owner, Work work, Done done) {
    auto *watcher = new QFutureWatcher<decltype(work())>(owner);
    QObject::connect(watcher, &QFutureWatcherBase::finished, owner, [watcher, done] {
        watcher->deleteLater();
        done(watcher->result());
    });
    watcher->setFuture(QtConcurrent::run(work));
}

const auto besideKey = QStringLiteral("subdl/saveBesideMedia");
const auto storedKey = QStringLiteral("subdl/credentialStored");
// How many pages one click may ask for while none has anything new.
constexpr int EmptyPages = 5;
// Set by versions up to 1.10 while the credential store held an OpenSubtitles key.
const auto oldStoredKey = QStringLiteral("openSubtitles/credentialStored");
}

// What became of a downloaded or cached subtitle, once its files are written.
struct OnlineSubtitles::Ready {
    enum Outcome { Loaded, Missing, Unreadable, NotCached, NotBeside } outcome = Missing;
    QString path;

    static Ready place(const Subdl::Subtitle &subtitle, const QString &cached, const QString &media, const QVariantMap &row) {
        if (media.isEmpty()) return {Loaded, cached};
        const auto beside = Subdl::saveBeside(media, row["language"].toString(), row["id"].toString(), subtitle);
        return beside.isEmpty() ? Ready{NotBeside, {}} : Ready{Loaded, beside};
    }
};

OnlineSubtitles::OnlineSubtitles(Playback &player, bool headless) : player(player), headless(headless) {
    if (!headless) {
#ifdef Q_OS_LINUX
        secretToolAvailable = SubtitleStore::secretToolAvailable;
#endif
        readCredential = SubtitleStore::load;
        writeCredential = SubtitleStore::save;
        eraseOpenSubtitles = SubtitleStore::forgetOpenSubtitles;
        client = std::make_unique<SubdlClient>(new QNetworkAccessManager(this), Updates::version());
        cacheDirectory = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/Subtitles";
        // Startup has better things to do first.
        QTimer::singleShot(5000, this, &OnlineSubtitles::forgetOpenSubtitles);
    }
#ifdef Q_OS_MACOS
    if (!headless) {
        const auto domain = CFSTR("com.406labs.player");
        // The default subtitle language still starts from this one.
        if (!settings.contains("openSubtitles/language")) {
            if (auto value = CFPreferencesCopyAppValue(CFSTR("openSubtitlesLanguage"), domain)) {
                if (CFGetTypeID(value) == CFStringGetTypeID())
                    settings.setValue("openSubtitles/language", QString::fromCFString(static_cast<CFStringRef>(value)));
                CFRelease(value);
            }
        }
        if (!settings.contains(besideKey) && !settings.contains("openSubtitles/saveBesideMedia")) {
            Boolean valid = false;
            const bool beside = CFPreferencesGetAppBooleanValue(CFSTR("openSubtitlesSaveBesideMedia"), domain, &valid);
            if (valid) settings.setValue(besideKey, beside);
        }
    }
#endif
    saveBesideMedia = settings.value(besideKey, settings.value("openSubtitles/saveBesideMedia", false)).toBool();
    connect(this, &OnlineSubtitles::optionsChanged, this, [this] { settings.setValue(besideKey, saveBesideMedia); });
    connect(&player, &Playback::mediaChanging, this, [this] {
        cancel();
        emit mediaChanged();
    });
    connect(&player, &Playback::mediaReady, this, &OnlineSubtitles::changed);
}

// If the store is locked, the setting stays and the next launch tries again. There's nothing
// for the user to do, so nothing is said either way.
void OnlineSubtitles::forgetOpenSubtitles() {
    if (!eraseOpenSubtitles || !settings.value(oldStoredKey).toBool()) return;
    inBackground(this, eraseOpenSubtitles, [this](bool forgotten) {
        if (forgotten) settings.remove(oldStoredKey);
    });
}

QString OnlineSubtitles::mediaPath() const { return player.loaded ? player.mediaPath() : QString(); }

QString OnlineSubtitles::storageWarning() const {
    if (!missingSecretTool) return {};
    return tr("Player needs libsecret-tools to save your API key. "
              "Run “sudo apt install libsecret-tools”, then reopen SubDL settings.");
}

QString OnlineSubtitles::storageWarningOr(const QString &message) const {
    return missingSecretTool ? storageWarning() : message;
}

QString OnlineSubtitles::suggestion() const {
    return QFileInfo(mediaPath()).completeBaseName().replace('.', ' ').replace('_', ' ').trimmed();
}

QString OnlineSubtitles::allowance() const {
    if (!configured() || !quota.known()) return {};
    if (quota.remaining > 0)
        return quota.limit > 0 ? tr("%1 of %2 downloads left today").arg(quota.remaining).arg(quota.limit)
                               : tr("%1 downloads left today").arg(quota.remaining);
    const auto now = QDateTime::currentDateTime();
    return quota.reset > now ? tr("No downloads left. You get more %1.").arg(SubdlClient::moment(quota.reset, now))
                             : tr("No downloads left today");
}

void OnlineSubtitles::begin(Operation op, const QString &message, bool error) {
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

void OnlineSubtitles::finish(const QString &message) { begin(Idle, message); }
void OnlineSubtitles::fail(const QString &message) { begin(Idle, message, true); }

void OnlineSubtitles::checkStore() {
    const bool missing = secretToolAvailable && !secretToolAvailable();
    if (missing == missingSecretTool) return;
    missingSecretTool = missing;
    emit changed();
}

void OnlineSubtitles::initialize() {
    if (busy()) return;
    const bool wasMissing = missingSecretTool;
    checkStore();
    // Retry the session's key once when the user installs the helper while Player is open.
    if (wasMissing && !missingSecretTool && temporary()) {
        persist(key, {});
        return;
    }
    if (initialized) {
        refreshAllowance();
        return;
    }
    initialized = true;
    if (headless) return;
    persisted = settings.value(storedKey).toBool();
    if (!persisted) return;
    if (missingSecretTool) {
        initialized = false;
        fail(storageWarning());
        return;
    }
    begin(Credentials, tr("Reading your saved API key…"));
    inBackground(this, [read = readCredential] {
        QByteArray data;
        return read(data) ? QString::fromLatin1(data) : QString();
    }, [this](const QString &saved) {
        if (!SubdlClient::validKey(saved)) {
            initialized = false;
            checkStore();
            fail(storageWarningOr(tr("Couldn’t read your saved API key. Unlock the system credential store and reopen this page, or enter the key again.")));
            return;
        }
        key = saved;
        finish({});
        refreshAllowance();
    });
}

void OnlineSubtitles::refreshAllowance() {
    if (!configured() || !client || account) return;
    account = client->account(key, [this, asked = key](const SubdlClient::Result &result) {
        if (asked != key || !result.ok()) return; // The next search or download explains what's wrong.
        quota = Subdl::accountQuota(QJsonDocument::fromJson(result.data).object(), QDateTime::currentDateTime());
        emit changed();
    });
}

void OnlineSubtitles::persist(const QString &value, const QString &message) {
    const auto apply = [this, value, message](bool saved) {
        if (!saved && !missingSecretTool) checkStore();
        if (!saved && persisted) {
            fail(storageWarningOr(tr("Couldn’t update the system credential store. Unlock it and try again.")));
            return;
        }
        if (value.isEmpty()) quota = {};
        key = value;
        initialized = true;
        if (saved) {
            persisted = configured();
            settings.setValue(storedKey, persisted);
        }
        finish(message);
        emit credentialsSaved();
    };
    begin(Credentials, {});
    if (missingSecretTool) checkStore();
    if (missingSecretTool || !writeCredential || (!persisted && value.isEmpty())) {
        apply(false);
        return;
    }
    inBackground(this, [bytes = value.toLatin1(), write = writeCredential] { return write(bytes); }, apply);
}

void OnlineSubtitles::saveKey(const QString &input) {
    if (busy()) return;
    const QString candidate = input.trimmed();
    begin(CheckingKey, {});
    if (!SubdlClient::validKey(candidate)) { fail(tr("Enter a valid API key without spaces.")); return; }
    if (!client) { fail(tr("Network disabled in headless mode.")); return; }
    // Asking for the account says nothing about the user's media and uses none of its allowance.
    active = client->account(candidate, [this, candidate, id = generation](const SubdlClient::Result &result) {
        if (id != generation) return;
        const auto answer = QJsonDocument::fromJson(result.data).object();
        if (result.problem == SubdlClient::Problem::Key) {
            fail(tr("SubDL rejected this API key. Check the key and try again."));
            return;
        }
        if (!result.ok() || !answer["usage"].isObject()) {
            auto shown = result;
            if (result.ok()) shown.problem = SubdlClient::Problem::Reply;
            fail(tr("Couldn’t check the API key. %1").arg(SubdlClient::explain(shown, SubdlClient::Account)));
            return;
        }
        quota = Subdl::accountQuota(answer, QDateTime::currentDateTime());
        if (candidate == key && persisted) {
            finish({});
            emit credentialsSaved();
            return;
        }
        persist(candidate, {});
    });
}

void OnlineSubtitles::cancelKeyCheck() {
    if (checkingKey()) abortRequest();
    else if (!keyError) return;
    finish({});
}

void OnlineSubtitles::removeKey() {
    if (busy()) return;
    SubdlClient::cancel(account);
    persist({}, tr("API key removed."));
}

void OnlineSubtitles::abortRequest() {
    ++generation;
    SubdlClient::cancel(active);
    active = nullptr;
    operation = Idle;
}

void OnlineSubtitles::cancel() {
    if (operation == Search || operation == Download) abortRequest();
    rows.clear();
    page = 0;
    more = false;
    lastSearch = {};
    searchMessage.clear();
    searchErrorTitle.clear();
    emit changed();
}

void OnlineSubtitles::search(const QString &title, int languageIndex, const QVariantMap &hints) {
    if (busy() || !configured() || !player.loaded) return;
    cancel();
    const auto language = SubtitleLanguage::choices().value(languageIndex, "en");
    lastSearch = title.trimmed() == suggestion() ? Subdl::searchFile(QFileInfo(mediaPath()).fileName(), language)
                                                 : Subdl::searchTitle(title, language, hints);
    begin(Search, tr("Searching SubDL…"));
    queryPage(1, EmptyPages);
}

void OnlineSubtitles::searchMore() {
    if (busy() || !hasMore() || !configured() || !player.loaded) return;
    begin(Search, tr("Searching SubDL…"));
    queryPage(page + 1, page + EmptyPages);
}

void OnlineSubtitles::queryPage(int number, int last) {
    if (lastSearch.query(number).isEmpty()) { fail(tr("Enter a movie or episode title to search.")); return; }
    if (!client) { fail(tr("Network disabled in headless mode.")); return; }
    active = client->search(key, lastSearch, number, [this, number, last, id = generation](const SubdlClient::Result &result) {
        if (id != generation) return;
        if (!result.ok()) { fail(SubdlClient::explain(result, SubdlClient::Searching)); return; }
        const auto found = Subdl::results(lastSearch, QJsonDocument::fromJson(result.data).object(), rows);
        if (!found) { fail(tr("SubDL sent a reply Player can’t read. Try again later.")); return; }
        const bool added = found->rows.size() > rows.size();
        if (!added && found->more && number < last) { queryPage(number + 1, last); return; }
        more = found->more && added;
        rows = found->rows;
        page = number;
        if (rows.isEmpty()) {
            finish(lastSearch.fileName.isEmpty() ? tr("No subtitles found. Check the title or try another language.")
                                                 : tr("No subtitles found for this file. Edit the text to search by title, or try another language."));
            return;
        }
        const auto count = rows.size() == 1 ? tr("1 result") : tr("%1 results").arg(rows.size());
        finish((found->title.isEmpty() ? count + '.' : tr("%1 for %2.").arg(count, found->title)) + ' ' +
               (found->guess ? tr("SubDL guessed the title. Edit the text to search for another.")
                             : tr("Choose a release that matches your video.")));
    });
}

void OnlineSubtitles::download(int index) {
    if (busy() || index < 0 || index >= rows.size() || !player.loaded || !configured() || cacheDirectory.isEmpty()) return;
    const auto row = rows.at(index).toMap();
    begin(Download, tr("Downloading subtitles…"));
    inBackground(this, [folder = cacheDirectory, media = saveBesideMedia ? mediaPath() : QString(), row] {
        QString path;
        const auto cached = Subdl::readCache(folder, row["id"].toString(), &path);
        return cached ? Ready::place(*cached, path, media, row) : Ready{};
    }, [this, row, id = generation](const Ready &ready) {
        if (id != generation) return;
        if (ready.outcome == Ready::Missing) fetch(row);
        else attach(ready, tr("Using cached subtitles"));
    });
}

void OnlineSubtitles::fetch(const QVariantMap &row) {
    if (!client) { fail(tr("Network disabled in headless mode.")); return; }
    active = client->download(key, row, [this, row, id = generation](const SubdlClient::Result &result) {
        if (id != generation) return;
        if (!result.ok()) {
            auto shown = result;
            if (result.problem == SubdlClient::Problem::Quota) {
                quota.remaining = 0;
                if (shown.quota.reset.isValid()) quota.reset = shown.quota.reset;
                else shown.quota.reset = quota.reset;
            }
            fail(SubdlClient::explain(shown, SubdlClient::Downloading));
            // SubDL counts some failed downloads too.
            if (result.problem != SubdlClient::Problem::Quota) refreshAllowance();
            return;
        }
        if (quota.remaining > 0) --quota.remaining;
        inBackground(this, [bytes = result.data, folder = cacheDirectory, media = saveBesideMedia ? mediaPath() : QString(), row] {
            const auto subtitle = Subdl::readSubtitle(bytes);
            if (!subtitle) return Ready{Ready::Unreadable, {}};
            const auto cached = Subdl::saveCache(folder, row["id"].toString(), *subtitle);
            return cached.isEmpty() ? Ready{Ready::NotCached, {}} : Ready::place(*subtitle, cached, media, row);
        }, [this, id](const Ready &ready) {
            if (id == generation) attach(ready, allowance().isEmpty() ? tr("Subtitles downloaded") : tr("Subtitles downloaded · %1").arg(allowance()));
        });
    });
}

void OnlineSubtitles::attach(const Ready &ready, const QString &notice) {
    switch (ready.outcome) {
    case Ready::Unreadable: fail(tr("This download has no subtitles Player can read. Choose another one.")); return;
    case Ready::NotCached: fail(tr("Couldn’t save the subtitles on this computer. Check that the disk has space.")); return;
    case Ready::NotBeside: fail(tr("Couldn’t save beside the media file. Turn that option off and try again to use Player’s own copy.")); return;
    case Ready::Missing: case Ready::Loaded: break;
    }
    if (!player.loaded || !player.addSubtitles(ready.path)) { fail(tr("Player couldn’t load these subtitles.")); return; }
    finish({});
    emit player.indicatorRequested("cc", notice, -1);
    emit attached();
}
