#pragma once

#include "SubdlClient.h"
#include <QNetworkReply>
#include <QPointer>
#include <QSettings>
#include <memory>

class Playback;

// Finds and downloads subtitles on SubDL with the user's own API key.
class OnlineSubtitles final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool configured READ configured NOTIFY changed)
    Q_PROPERTY(QString storageWarning READ storageWarning NOTIFY changed)
    Q_PROPERTY(bool temporary READ temporary NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool checkingKey READ checkingKey NOTIFY changed)
    Q_PROPERTY(bool keyError MEMBER keyError NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString searchErrorTitle MEMBER searchErrorTitle NOTIFY changed)
    Q_PROPERTY(bool settingsError MEMBER settingsError NOTIFY changed)
    Q_PROPERTY(QString allowance READ allowance NOTIFY changed)
    Q_PROPERTY(QString mediaPath READ mediaPath NOTIFY changed)
    Q_PROPERTY(QString suggestion READ suggestion NOTIFY changed)
    Q_PROPERTY(bool saveBesideMedia MEMBER saveBesideMedia NOTIFY optionsChanged)
    Q_PROPERTY(QVariantList results READ results NOTIFY changed)
    Q_PROPERTY(bool hasMore READ hasMore NOTIFY changed)
public:
    OnlineSubtitles(Playback &player, bool headless);
    bool configured() const { return !key.isEmpty(); }
    QString storageWarning() const;
    bool temporary() const { return configured() && !persisted; }
    bool busy() const { return operation != Idle; }
    bool checkingKey() const { return operation == CheckingKey; }
    QString message() const { return settingsMessage; }
    QString status() const { return searchMessage; }
    // Today's remaining downloads, or nothing until SubDL has said.
    QString allowance() const;
    QString mediaPath() const;
    QString suggestion() const;
    QVariantList results() const { return rows; }
    bool hasMore() const { return more; }

    // Reads the saved key the first time, then asks SubDL for today's remaining downloads.
    Q_INVOKABLE void initialize();
    Q_INVOKABLE void saveKey(const QString &key);
    Q_INVOKABLE void cancelKeyCheck();
    Q_INVOKABLE void removeKey();
    // Searches by the video's file name until the user edits the suggested title.
    Q_INVOKABLE void search(const QString &title, int languageIndex, const QVariantMap &hints);
    Q_INVOKABLE void searchMore();
    Q_INVOKABLE void download(int index);
    Q_INVOKABLE void cancel();

signals:
    void changed();
    void optionsChanged();
    void credentialsSaved();
    void attached();
    void mediaChanged();

private:
    friend class OnlineSubtitlesFixture;
    enum Operation { Idle, CheckingKey, Credentials, Search, Download };
    struct Ready;
    void forgetOpenSubtitles();
    void begin(Operation op, const QString &message, bool error = false);
    void finish(const QString &message);
    void fail(const QString &message);
    void checkStore();
    QString storageWarningOr(const QString &message) const;
    void persist(const QString &value, const QString &message);
    void refreshAllowance();
    void abortRequest();
    void queryPage(int number, int last);
    void fetch(const QVariantMap &row);
    void attach(const Ready &ready, const QString &notice);
    Playback &player;
    const bool headless;
    QSettings settings;
    std::unique_ptr<SubdlClient> client;
    QString cacheDirectory;
    QPointer<QNetworkReply> active, account;
    QString key;
    Subdl::Quota quota;
    std::function<bool()> secretToolAvailable;
    std::function<bool(QByteArray &)> readCredential;
    std::function<bool(const QByteArray &)> writeCredential;
    std::function<bool()> eraseOpenSubtitles;
    bool missingSecretTool = false;
    Operation operation = Idle;
    bool initialized = false, persisted = false, saveBesideMedia = false;
    int page = 0;
    bool more = false;
    unsigned generation = 0;
    QString settingsMessage, searchMessage;
    QString searchErrorTitle;
    bool settingsError = false, keyError = false;
    Subdl::Search lastSearch;
    QVariantList rows;
};
