#pragma once
#include <QCryptographicHash>
#include <QNetworkAccessManager>
#include <QTemporaryFile>
#include <QVariant>
#include <memory>

class WhisperProcess;

class TranscriptionModels final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList items READ items NOTIFY changed)
    Q_PROPERTY(QString preferred READ preferred WRITE setPreferred NOTIFY preferredChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString activeId READ activeId NOTIFY changed)
    Q_PROPERTY(QString errorId READ errorId NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY transferred)
public:
    struct Model {
        QString id, name, detail;
        QUrl url;
        qint64 bytes;
        QByteArray sha;
    };
    struct File {
        QString path;
        QByteArray sha;
        QString stamp;
        bool current() const;
    };
    static QList<Model> catalog();
    static QList<Model> translationCatalog();
    explicit TranscriptionModels(QNetworkAccessManager &network, QString directory = {}, QString helper = {},
                                 QList<Model> models = catalog());
    ~TranscriptionModels() override;
    QVariantList items() const;
    QString preferred() const { return selection; }
    void setPreferred(const QString &id);
    bool busy() const { return !active.isEmpty(); }
    QString activeId() const { return active; }
    QString errorId() const { return failed; }
    QString status() const { return message; }
    QString error() const { return failure; }
    double progress() const;
    File resolve(const QString &id) const;
    void setInUse(const QString &model, bool enhanced);
    Q_INVOKABLE QVariantMap missing(const QString &id, bool enhanced) const;
    Q_INVOKABLE void download(const QString &id, bool enhanced);
    void download(const QStringList &ids);
    Q_INVOKABLE void link(const QString &id, const QUrl &url);
    Q_INVOKABLE void remove(const QString &id);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void refresh();
signals:
    void preferredChanged();
    void changed();
    void transferred();
private:
    QNetworkAccessManager &network;
    const QString directory, helper;
    const QList<Model> models;
    QString selection, active, message, failure, failed;
    QStringList queue, inUse;
    QNetworkReply *reply = nullptr;
    WhisperProcess *probe = nullptr;
    std::unique_ptr<QTemporaryFile> part;
    QCryptographicHash hash{QCryptographicHash::Sha256};
    const Model *find(const QString &id) const;
    QString managedPath(const Model &model) const;
    void remember(const QString &id, const File &file, bool linked);
    void stop(const QString &reason = {});
    void nextDownload();
    void receive();
};
