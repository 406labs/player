#pragma once

#include "OpenSubtitlesData.h"
#include <QElapsedTimer>
#include <QNetworkAccessManager>
#include <QSettings>
#include <functional>

class Playback;

class OpenSubtitles final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool configured READ configured NOTIFY changed)
    Q_PROPERTY(bool signedIn READ signedIn NOTIFY changed)
    Q_PROPERTY(bool passwordSaved READ passwordSaved NOTIFY changed)
    Q_PROPERTY(QString rememberLabel READ rememberLabel CONSTANT)
    Q_PROPERTY(QString storageWarning READ storageWarning NOTIFY changed)
    Q_PROPERTY(bool needsSignIn READ needsSignIn NOTIFY changed)
    Q_PROPERTY(QString username READ username NOTIFY changed)
    Q_PROPERTY(bool temporary READ temporary NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool checkingKey READ checkingKey NOTIFY changed)
    Q_PROPERTY(bool keyError MEMBER keyError NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString searchErrorTitle MEMBER searchErrorTitle NOTIFY changed)
    Q_PROPERTY(bool settingsError MEMBER settingsError NOTIFY changed)
    Q_PROPERTY(QString mediaPath READ mediaPath NOTIFY changed)
    Q_PROPERTY(QString suggestion READ suggestion NOTIFY changed)
    Q_PROPERTY(QStringList languages READ languages CONSTANT)
    Q_PROPERTY(int language MEMBER language NOTIFY languageChanged)
    Q_PROPERTY(bool saveBesideMedia MEMBER saveBesideMedia NOTIFY optionsChanged)
    Q_PROPERTY(QVariantList results READ results NOTIFY changed)
    Q_PROPERTY(bool hasMore READ hasMore NOTIFY changed)
public:
    OpenSubtitles(Playback &player, bool headless);
    bool configured() const { return !credentials["key"].toString().isEmpty(); }
    bool signedIn() const { return !credentials["token"].toString().isEmpty(); }
    bool passwordSaved() const { return remembered; }
    QString rememberLabel() const;
    QString storageWarning() const;
    QString username() const { return credentials["username"].toString(); }
    bool needsSignIn() const { return !signedIn() && !username().isEmpty(); }
    bool temporary() const { return configured() && !persisted; }
    bool busy() const { return operation != Idle; }
    bool checkingKey() const { return operation == CheckingKey; }
    QString message() const { return settingsMessage; }
    QString status() const { return searchMessage; }
    QString mediaPath() const;
    QString suggestion() const;
    QStringList languages() const;
    QVariantList results() const { return rows; }
    bool hasMore() const { return page > 0 && page < pages; }

    Q_INVOKABLE void initialize();
    Q_INVOKABLE void saveKey(const QString &key);
    Q_INVOKABLE void cancelKeyCheck();
    Q_INVOKABLE void removeKey();
    Q_INVOKABLE void signIn(const QString &username, const QString &password, bool remember);
    Q_INVOKABLE void forgetPassword();
    Q_INVOKABLE void signOut();
    Q_INVOKABLE void search(const QString &title, int languageIndex, bool useHash, const QVariantMap &hints);
    Q_INVOKABLE void more();
    Q_INVOKABLE void download(int index);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void cancelLogin();

signals:
    void changed();
    void optionsChanged();
    void languageChanged();
    void credentialsSaved();
    void attached();
    void mediaChanged();

private:
    friend class OpenSubtitlesFixture;
    using Response = std::function<void(const QByteArray &)>;
    using Retry = std::function<void()>;
    enum Operation { Idle, CheckingKey, Credentials, Login, Search, Download };
    void begin(Operation op, const QString &message, bool error = false);
    void finish(const QString &message);
    void fail(const QString &message);
    void checkStore();
    QString storageWarningOr(const QString &message) const;
    void persist(const QJsonObject &value, const QString &message, bool rejected = false, Retry retry = {});
    void login(const QString &name, const QString &password, bool remember, Retry retry = {});
    void renew(Retry retry);
    void rejectSession();
    void send(QNetworkRequest request, const QJsonObject &body, std::function<void(QNetworkReply *)> done);
    void request(const QString &endpoint, const QJsonObject &body, Response done,
                 const QByteArray &query = {}, const QUrl &file = {}, bool retried = false, bool redirected = false);
    void queryPage(int number);
    void attach(const QVariantMap &row, const QString &path, const QByteArray &data, const QString &notice);
    void abortRequest();
    Playback &player;
    const bool headless;
    QSettings settings;
    QNetworkAccessManager *network = nullptr;
    QString cacheDirectory;
    QNetworkReply *active = nullptr;
    QJsonObject credentials;
    std::function<bool()> secretToolAvailable;
    std::function<bool(QByteArray &)> readCredential;
    std::function<bool(const QByteArray &)> writeCredential;
    bool remembered = false;
    bool missingSecretTool = false;
    QElapsedTimer lastLogin;
    Operation operation = Idle;
    bool initialized = false, persisted = false, saveBesideMedia = false;
    int language = 0, page = 0, pages = 0;
    unsigned generation = 0;
    QString settingsMessage, searchMessage;
    QString searchErrorTitle;
    bool settingsError = false, keyError = false;
    SubtitleData::Search lastSearch;
    QVariantList rows;
};
