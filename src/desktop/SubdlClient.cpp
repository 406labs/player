#include "SubdlClient.h"

#include <QJsonDocument>
#include <QLocale>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QTimer>

SubdlClient::SubdlClient(QNetworkAccessManager *network, const QString &version, QObject *parent,
                         const Subdl::Endpoints &endpoints)
    : QObject(parent), network(network), agent("Player v" + version.toLatin1()), endpoints(endpoints) {}

bool SubdlClient::validKey(const QString &key) {
    static const QRegularExpression safe(R"(\A[!-~]{1,1024}\z)");
    return safe.match(key).hasMatch();
}

QNetworkReply *SubdlClient::account(const QString &key, Done done) {
    QUrl url = endpoints.api;
    url.setPath("/api/v2/me");
    return get(url, key, Account, std::move(done));
}

QNetworkReply *SubdlClient::search(const QString &key, const Subdl::Search &search, int page, Done done) {
    QUrl url = endpoints.api;
    url.setPath(search.path());
    url.setQuery(QString::fromLatin1(search.query(page)), QUrl::StrictMode);
    return get(url, key, Searching, std::move(done));
}

QNetworkReply *SubdlClient::download(const QString &key, const QVariantMap &row, Done done) {
    QUrl url;
    const auto link = row["link"].toString();
    if (link.isEmpty()) {
        url = endpoints.api;
        url.setPath("/api/v2/subtitles/" + row["id"].toString() + "/download");
        url.setQuery("format=file");
    } else {
        url = endpoints.file(link);
    }
    return get(url, key, Downloading, std::move(done));
}

void SubdlClient::cancel(QNetworkReply *reply) {
    if (!reply) return;
    reply->disconnect();
    reply->abort();
    reply->deleteLater();
}

static constexpr auto oversized = "subdlOversized";

static SubdlClient::Result read(QNetworkReply *reply, SubdlClient::Action action) {
    using Problem = SubdlClient::Problem;
    SubdlClient::Result result;
    result.code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    // Aborting closes the reply, so it can't say afterwards how much had arrived.
    if (reply->property(oversized).toBool() || reply->bytesAvailable() > Subdl::MaxBytes) {
        result.problem = Problem::Size;
        return result;
    }
    if (reply->isOpen()) result.data = reply->readAll();
    const auto now = QDateTime::currentDateTimeUtc();
    const auto header = [reply](const char *name) { return QString::fromLatin1(reply->rawHeader(name)); };
    const auto count = [&header](const char *name) {
        bool valid = false;
        const int value = header(name).toInt(&valid);
        return valid ? value : -1;
    };
    result.quota = {count("X-RateLimit-Limit"), count("X-RateLimit-Remaining"), Subdl::resetTime(header("X-RateLimit-Reset"), now)};

    const int code = result.code;
    if (!code) { result.problem = Problem::Offline; return result; }
    if (code >= 300 && code < 400) { result.problem = Problem::Redirect; return result; }
    // The reason is an object in some replies and plain text in others.
    const auto document = QJsonDocument::fromJson(result.data).object();
    const auto error = document["error"];
    const auto reason = error.isObject() ? error.toObject()["code"].toString() : error.toString();
    if (code >= 200 && code < 300) {
        if (reply->error() != QNetworkReply::NoError) result.problem = Problem::Offline;
        else if (action != SubdlClient::Downloading && document.isEmpty()) result.problem = Problem::Reply;
        return result;
    }
    if (reason.contains("quota")) result.problem = Problem::Quota;
    else if (code == 401) result.problem = Problem::Key;
    // A proxy or firewall in between also answers 403, without SubDL's reason.
    else if (code == 403) result.problem = reason.isEmpty() ? Problem::Refused : Problem::Key;
    else if (code == 402) result.problem = Problem::Plan;
    else if (code == 404 && action == SubdlClient::Downloading) result.problem = Problem::Missing;
    else if (code == 429) result.problem = result.quota.remaining == 0 && result.quota.reset > now.addSecs(120) ? Problem::Quota : Problem::Hurry;
    else result.problem = code >= 500 ? Problem::Down : Problem::Refused;
    return result;
}

QNetworkReply *SubdlClient::get(const QUrl &url, const QString &key, Action action, Done done) {
    QNetworkRequest request(url);
    request.setRawHeader("User-Agent", agent);
    request.setTransferTimeout(30'000);
    // Player never follows SubDL anywhere else.
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    if (action != Downloading) request.setRawHeader("Accept", "application/json");
    if (!endpoints.trusts(url) || !validKey(key)) {
        QTimer::singleShot(0, this, [done, valid = validKey(key)] {
            Result result;
            result.problem = valid ? Problem::Redirect : Problem::Key;
            done(result);
        });
        return nullptr;
    }
    if (endpoints.takesKey(url)) request.setRawHeader("Authorization", "Bearer " + key.toLatin1());
    auto *reply = network->get(request);
    reply->setReadBufferSize(Subdl::MaxBytes + 1);
    connect(reply, &QNetworkReply::readyRead, reply, [reply] {
        if (reply->bytesAvailable() <= Subdl::MaxBytes) return;
        reply->setProperty(oversized, true);
        reply->abort();
    });
    QTimer::singleShot(deadline, reply, &QNetworkReply::abort);
    connect(reply, &QNetworkReply::finished, this, [reply, action, done] {
        reply->deleteLater();
        done(read(reply, action));
    });
    return reply;
}

QString SubdlClient::moment(const QDateTime &time, const QDateTime &now) {
    const auto local = time.toLocalTime(), today = now.toLocalTime();
    const auto clock = QLocale().toString(local.time(), QLocale::ShortFormat);
    if (local.date() == today.date()) return tr("today at %1").arg(clock);
    if (local.date() == today.date().addDays(1)) return tr("tomorrow at %1").arg(clock);
    return tr("on %1 at %2").arg(QLocale().toString(local.date(), QLocale::ShortFormat), clock);
}

QString SubdlClient::explain(const Result &result, Action action, const QDateTime &now) {
    switch (result.problem) {
    case Problem::None: return {};
    case Problem::Offline: return tr("Couldn’t reach SubDL. Check your internet connection and try again.");
    case Problem::Key: return tr("SubDL rejected your API key. Copy it again from your SubDL account and save it in Settings → SubDL.");
    case Problem::Plan: return tr("This needs a paid SubDL plan. Your key still works for searches and downloads.");
    case Problem::Quota: {
        const auto used = action == Downloading ? tr("You’ve used all of today’s SubDL downloads.")
                                                : tr("You’ve used all of today’s SubDL searches.");
        return used + ' ' + (result.quota.reset.isValid() ? tr("You get more %1.").arg(moment(result.quota.reset, now))
                                                          : tr("Try again tomorrow."));
    }
    case Problem::Hurry: return tr("Too many requests to SubDL. Wait a moment and try again.");
    case Problem::Missing: return tr("SubDL no longer has this subtitle. Choose another one.");
    case Problem::Down: return tr("SubDL isn’t working right now (HTTP %1). Try again later.").arg(result.code);
    case Problem::Refused: return tr("SubDL refused the request (HTTP %1). Try again later.").arg(result.code);
    case Problem::Redirect: return tr("Player blocked an unexpected address from SubDL.");
    case Problem::Size: return tr("SubDL sent more data than Player accepts.");
    case Problem::Reply: return tr("SubDL sent a reply Player can’t read. Try again later.");
    }
    return {};
}
