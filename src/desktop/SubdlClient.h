#pragma once

#include "SubdlData.h"
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QObject>
#include <functional>

// Sends one request at a time to SubDL and explains what went wrong. It keeps no key, and
// neither the key nor anything SubDL says about it reaches a message or a log.
class SubdlClient final : public QObject {
    Q_OBJECT
public:
    enum Action { Account, Searching, Downloading };
    enum class Problem { None, Offline, Key, Plan, Quota, Hurry, Missing, Down, Refused, Redirect, Size, Reply };
    struct Result {
        Problem problem = Problem::None;
        int code = 0;
        QByteArray data;
        Subdl::Quota quota;
        bool ok() const { return problem == Problem::None; }
    };
    using Done = std::function<void(const Result &)>;

    SubdlClient(QNetworkAccessManager *network, const QString &version, QObject *parent = nullptr,
                const Subdl::Endpoints &endpoints = {});
    static bool validKey(const QString &key);
    // Each returns the reply, which cancel() can stop. `done` isn't called after that.
    QNetworkReply *account(const QString &key, Done done);
    QNetworkReply *search(const QString &key, const Subdl::Search &search, int page, Done done);
    // Fetches a row from Subdl::results.
    QNetworkReply *download(const QString &key, const QVariantMap &row, Done done);
    static void cancel(QNetworkReply *reply);

    static QString explain(const Result &result, Action action, const QDateTime &now = QDateTime::currentDateTime());
    // "today at 19:00", "tomorrow at 02:00" or a date, in the user's own time.
    static QString moment(const QDateTime &time, const QDateTime &now);

    // The longest a whole request may take, however slowly data arrives.
    int deadline = 60'000;

private:
    QNetworkReply *get(const QUrl &url, const QString &key, Action action, Done done);
    QNetworkAccessManager *const network;
    const QByteArray agent;
    const Subdl::Endpoints endpoints;
};
