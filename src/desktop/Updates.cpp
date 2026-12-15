#include "Updates.h"
#include "UpdateInstall.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSettings>
#include <QSysInfo>
#include <array>
#include <optional>

namespace {
constexpr int day = 24 * 60 * 60;
constexpr auto lastCheck = "updates/lastCheck";
// Compare the three numeric components, then beta < RC < final and the sequence number.
std::optional<std::array<int, 5>> parts(const QString &version) {
    static const QRegularExpression pattern(
        R"(\A(0|[1-9]\d{0,7})\.(0|[1-9]\d{0,7})\.(0|[1-9]\d{0,7})(?:-(beta|rc)\.([1-9]\d{0,7}))?\z)");
    auto match = pattern.match(version);
    if (!match.hasMatch()) return {};
    const int stage = match.capturedStart(4) < 0 ? 2 : match.captured(4) == "rc" ? 1 : 0;
    return std::array<int, 5>{match.captured(1).toInt(), match.captured(2).toInt(),
        match.captured(3).toInt(), stage, match.captured(5).toInt()};
}

QNetworkRequest request(const QUrl &url) {
    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", "406labs-PlayerQt/" PLAYER_QT_VERSION);
    req.setTransferTimeout(30000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setMaximumRedirectsAllowed(5);
    return req;
}
}

QString QtRelease::filename() const {
#if defined(Q_OS_MACOS)
    const QString platform = "macOS";
#elif defined(Q_OS_WIN)
    const QString platform = "Windows";
#else
    const QString platform = "Linux";
#endif
    const auto arch = QSysInfo::buildCpuArchitecture();
    const bool package = installer && platform == "Windows";
    const auto suffix = platform == "Linux" ? ".deb" : package ? ".msi" : ".zip";
    // The Windows Installer package and the Player.app successor never carried the Qt name.
    return (playerBundle || package ? "Player-" : "Player-Qt-") + version + "-" + platform + "-" + arch + suffix;
}

QUrl QtRelease::url() const {
    const auto prefix = unified ? QStringLiteral("v") : QStringLiteral("qt-v");
    return QUrl("https://github.com/406labs/player/releases/download/" + prefix + version + "/" + filename());
}

bool QtRelease::newer(const QString &next, const QString &current) {
    const auto a = parts(next), b = parts(current);
    return a && b && *a > *b;
}

bool QtRelease::consider(const QByteArray &page, bool beta, const QString &current, bool installedAsPlayer) {
    const auto document = QJsonDocument::fromJson(page);
    if (!document.isArray()) return false;
    const bool package = installer;
    for (const auto entry : document.array()) {
        const auto row = entry.toObject();
        if (row["draft"].toBool(true)) continue;
        const auto tag = row["tag_name"].toString();
        QtRelease candidate;
        candidate.installer = package;
        candidate.unified = tag.startsWith("v");
        if (!candidate.unified && (!tag.startsWith("qt-v") || installedAsPlayer)) continue;
        candidate.version = tag.mid(candidate.unified ? 1 : 4);
        const bool preview = candidate.version.contains('-');
        if (preview && candidate.unified != candidate.version.contains("-rc.")) continue;
        if ((preview && !beta) || !row["prerelease"].isBool() || row["prerelease"].toBool() != preview ||
            !newer(candidate.version, version.isEmpty() ? current : version)) continue;
        // A shared release carries the side-by-side Qt packages too.
        // Old Swift-only releases must never be offered to either Qt identity.
        const auto assets = row["assets"].toArray();
        if (candidate.unified) {
            const auto qtName = candidate.filename();
            bool includesQt = false;
            for (const QJsonValue asset : assets)
                if (asset["name"].toString() == qtName && asset["state"].toString() == "uploaded")
                    includesQt = true;
            if (!includesQt) continue;
            candidate.playerBundle = installedAsPlayer;
        }
        for (const QJsonValue asset : assets) {
            const auto data = asset.toObject();
            if (data["name"].toString() != candidate.filename() || data["state"] != "uploaded") continue;
            candidate.size = data["size"].toInteger();
            const auto digest = data["digest"].toString();
            static const QRegularExpression sha(R"(\Asha256:[a-f0-9]{64}\z)");
            if (sha.match(digest).hasMatch() && candidate.size > 0 && candidate.size <= 1024LL * 1024 * 1024)
                candidate.digest = QByteArray::fromHex(digest.mid(7).toLatin1());
            *this = candidate;
            break;
        }
    }
    return true;
}

QString Updates::version() { return QStringLiteral(PLAYER_QT_VERSION); }

Updates::Updates(QNetworkAccessManager &network, bool headless)
    : network(network), offline(headless), installed(currentInstallation(QCoreApplication::applicationDirPath())) {
    QSettings prefs;
    includeBeta = prefs.value("updates/beta", version().contains('-')).toBool();
    autoCheck = prefs.value("updates/automatic", true).toBool();
    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, this, &Updates::check);
    // The administrator who installed Player for every user also installs its updates.
    if (installed == Installation::Machine)
        show("managed", tr("Player was installed for all users. Your administrator installs its updates."));
    schedule();
}

Updates::~Updates() { stopRequest(); }

void Updates::schedule() {
    timer.stop();
    if (offline || installed == Installation::Machine || !autoCheck
            || (state != "idle" && state != "current" && state != "error")) return;
    const auto elapsed = QDateTime::currentSecsSinceEpoch() - QSettings().value(lastCheck).toLongLong();
    timer.start(elapsed < 0 || elapsed >= day ? 10000 : int(day - elapsed) * 1000);
}

void Updates::setAutomatic(bool value) {
    if (autoCheck == value) return;
    autoCheck = value;
    QSettings().setValue("updates/automatic", value);
    schedule();
    emit changed();
}

void Updates::setBeta(bool value) {
    if (includeBeta == value || state == "installing" || state == "managed") return;
    cancel();
    includeBeta = value;
    QSettings().setValue("updates/beta", value);
    QSettings().remove(lastCheck);
    check();
}

void Updates::show(const QString &next, const QString &text) {
    state = next;
    message = text;
    emit changed();
}

void Updates::stopRequest() {
    if (!reply) return;
    auto *old = reply.data();
    reply.clear();
    old->disconnect(this);
    old->abort();
    old->deleteLater();
}

void Updates::cancel() {
    if (state == "installing" || state == "managed") return;
    stopRequest();
    download.close();
    staging.reset();
    release = {};
    show("idle", {});
    timer.stop();
    if (autoCheck && !offline) timer.start(day * 1000);
}

void Updates::fail(const QString &reason) {
    stopRequest();
    download.close();
    staging.reset();
    release = {};
    show("error", reason);
    if (autoCheck && !offline) timer.start(3600000);
}

void Updates::check() {
    if (state == "checking" || state == "installing" || state == "downloading" || state == "ready"
            || state == "managed") return;
    stopRequest();
    timer.stop();
    release = {};
    release.installer = installed == Installation::User;
    if (offline) {
        show("idle", tr("Online checks are disabled during headless tests."));
        return;
    }
    show("checking", tr("Checking for updates…"));
    getPage(1);
}

void Updates::getPage(int number) {
    page.clear();
    reply = network.get(request(QUrl(QString("https://api.github.com/repos/406labs/player/releases?per_page=100&page=%1").arg(number))));
    connect(reply, &QNetworkReply::readyRead, this, [this] {
        page += reply->readAll();
        if (page.size() > 8 * 1024 * 1024) fail(tr("The release list is too large. Try again later."));
    });
    connect(reply, &QNetworkReply::finished, this, [this, number] {
        auto *result = reply.data();
        reply.clear();
        result->deleteLater();
        if (result->error() || result->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200) {
            fail(tr("Couldn’t check GitHub for updates. Check your connection and try again."));
            return;
        }
        page += result->readAll();
        bool installedAsPlayer = false;
#ifdef Q_OS_MACOS
        installedAsPlayer = QCoreApplication::applicationFilePath().endsWith("/Contents/MacOS/Player");
#endif
        if (!release.consider(page, includeBeta, version(), installedAsPlayer)) {
            fail(tr("GitHub returned an unreadable release list."));
            return;
        }
        if (result->rawHeader("Link").contains("rel=\"next\"")) {
            if (number >= 10) { fail(tr("Couldn’t finish reading the release list.")); return; }
            getPage(number + 1);
            return;
        }
        if (release.version.isEmpty()) {
            QSettings().setValue(lastCheck, QDateTime::currentSecsSinceEpoch());
            show("current", tr("No newer Player release is available for this system on this channel."));
            schedule();
        } else if (release.digest.isEmpty()) {
            fail(tr("The release is missing a valid size or SHA-256 checksum. Download blocked."));
        } else {
            // Check again on the next launch if the offer was left pending.
            QSettings().remove(lastCheck);
            show("available", tr("Player %1 is available (%2 MB).").arg(release.version).arg(release.size / 1000000.0, 0, 'f', 1));
        }
    });
}

void Updates::downloadUpdate() {
    if (offline || state != "available" || release.digest.size() != 32) return;
    staging = std::make_unique<QTemporaryDir>(UpdateInstall::directoryTemplate());
    if (!staging->isValid()) { fail(tr("Can’t stage an update here. Check installation folder permissions.")); return; }
    download.setFileName(staging->filePath(release.filename()));
    if (!download.open(QIODevice::WriteOnly | QIODevice::NewOnly)) { fail(tr("Couldn’t create the download file.")); return; }
    hash.reset();
    show("downloading", tr("Downloading Player %1…").arg(release.version));
    emit transferred();
    reply = network.get(request(release.url()));
    reply->setReadBufferSize(512 * 1024);
    connect(reply, &QNetworkReply::readyRead, this, &Updates::readChunk);
    connect(reply, &QNetworkReply::finished, this, [this] {
        readChunk();
        if (!reply) return;
        auto *result = reply.data();
        reply.clear();
        result->deleteLater();
        if (result->error() || result->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200) {
            fail(tr("Download interrupted. Check your connection and try again."));
            return;
        }
        if (!download.flush() || download.size() != release.size || hash.result() != release.digest) {
            fail(tr("The downloaded update failed verification. Nothing was installed."));
            return;
        }
        download.close();
        show("ready", tr("Player %1 is verified. Restart to install it.").arg(release.version));
    });
}

void Updates::readChunk() {
    const auto chunk = reply->readAll();
    if (chunk.isEmpty()) return;
    if (download.pos() + chunk.size() > release.size || download.write(chunk) != chunk.size()) {
        fail(tr("Couldn’t save the update. Check free space and retry."));
        return;
    }
    hash.addData(chunk);
    emit transferred();
}

void Updates::install() {
    if (offline || state != "ready") return;
    show("installing", tr("Preparing the update…"));
    UpdateInstall::start(this, *staging, download.fileName(), release, [this](const QString &error) {
        if (!error.isEmpty()) { fail(error); return; }
        staging->setAutoRemove(false);
        QCoreApplication::quit();
    });
}
