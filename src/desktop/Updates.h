#pragma once

#include "Installation.h"
#include "ReleaseNotes.h"
#include <QCryptographicHash>
#include <QFile>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QSet>
#include <QTemporaryDir>
#include <QTimer>
#include <memory>

struct QtRelease {
    QString version;
    QByteArray digest;
    qint64 size = 0;
    // A copy updates with the kind of package it came from.
    Installation package = Installation::Portable;
    QString filename() const;
    QUrl url() const;
    static bool newer(const QString &next, const QString &current);
    bool consider(const QByteArray &page, bool beta, const QString &current);
};

class Updates final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(bool beta READ beta WRITE setBeta NOTIFY changed)
    Q_PROPERTY(bool automatic READ automatic WRITE setAutomatic NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString phase READ phase NOTIFY changed)
    Q_PROPERTY(bool checking READ checking NOTIFY changed)
    Q_PROPERTY(QString available READ available NOTIFY changed)
    // What changed in each version the available update brings, newest first.
    Q_PROPERTY(QVariantList notes READ notes NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY transferred)
public:
    explicit Updates(QNetworkAccessManager &network, bool headless);
    ~Updates() override;
    static QString version();
    bool automatic() const { return autoCheck; }
    bool beta() const { return includeBeta; }
    QString phase() const { return state; }
    bool checking() const { return state == "checking" || (state == "available" && reply); }
    QString status() const { return message; }
    QString available() const { return release.version; }
    QVariantList notes() const { return release.version.isEmpty() ? QVariantList() : offered; }
    double progress() const { return release.size ? double(download.size()) / release.size : 0; }
    void setAutomatic(bool value);
    void setBeta(bool value);
    Q_INVOKABLE bool takeAnnouncement();
    Q_INVOKABLE void check();
    Q_INVOKABLE void downloadUpdate();
    Q_INVOKABLE void install();
    Q_INVOKABLE void cancel();
signals:
    void changed();
    void transferred();
private:
    void schedule(int delayMs);
    void startCheck();
    void getPage(int number);
    void fail(const QString &reason);
    void show(const QString &next, const QString &text);
    void readChunk();
    void stopRequest();
    QNetworkAccessManager &network;
    const bool offline;
    const Installation installed;
    QTimer timer{this};
    bool autoCheck, includeBeta;
    QString state = "idle", message;
    QtRelease release, candidate;
    QList<ReleaseNote> published;
    QVariantList offered;
    QSet<QString> announced;
    QPointer<QNetworkReply> reply;
    QByteArray page;
    std::unique_ptr<QTemporaryDir> staging;
    QFile download;
    QCryptographicHash hash{QCryptographicHash::Sha256};
};
