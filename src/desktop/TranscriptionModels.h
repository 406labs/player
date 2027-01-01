#pragma once
#include "FinishedFiles.h"
#include "JobFolder.h"
#include "ModelCatalog.h"
#include <QCryptographicHash>
#include <QNetworkAccessManager>
#include <QVariant>
#include <memory>

class WhisperProcess;

class TranscriptionModels final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList items READ items NOTIFY changed)
    Q_PROPERTY(QString preferred READ preferred WRITE setPreferred NOTIFY preferredChanged)
    // Look for dialogue the first pass missed.
    Q_PROPERTY(bool extraPass READ extraPass WRITE setExtraPass NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString activeId READ activeId NOTIFY changed)
    Q_PROPERTY(QString errorId READ errorId NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QString formError READ formError NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY transferred)
public:
    using Model = ModelCatalog::Model;
    struct File {
        QString path;
        QByteArray sha;
        QString stamp;
        bool current() const;
    };
    explicit TranscriptionModels(QNetworkAccessManager &network, QString directory = {}, QString helper = {},
                                 ModelCatalog catalog = ModelCatalog::speech());
    ~TranscriptionModels() override;
    QVariantList items() const;
    // The model to use now. After an app update recommends a new model, this
    // stays on the one already on disk until the user updates it.
    QString preferred() const;
    void setPreferred(const QString &id);
    const Model *find(const QString &id) const { return catalog.find(id); }
    QString detector() const;
    // The model for a job nobody chose one for: the preferred one, or another
    // that's already on disk before asking for a download.
    QString usable(const QString &language) const;
    // The recommended model and the faster one.
    QVariantList offered() const;
    QString faster() const { return standIn(catalog.faster); }
    bool extraPass() const;
    void setExtraPass(bool on);
    // Models people can still get that understand a language.
    QStringList supporting(const QString &language) const;
    bool busy() const { return !active.isEmpty(); }
    QString activeId() const { return active; }
    QString errorId() const { return failed; }
    QString status() const { return message; }
    QString error() const { return failure; }
    // The same outside Settings, which has the button for a file someone already has.
    QString formError() const { return directions.isEmpty() ? failure : directions; }
    double progress() const;
    File resolve(const QString &id) const;
    void setInUse(const QString &model, bool enhanced);
    // Keeps the files of a job that hasn't reached them yet. They can still
    // be downloaded.
    void reserve(const QStringList &ids);
    Q_INVOKABLE QVariantMap missing(const QString &id, bool enhanced) const;
    Q_INVOKABLE void download(const QString &id, bool enhanced);
    void download(const QStringList &ids);
    Q_INVOKABLE void link(const QString &id, const QUrl &url);
    // Unlinks a file, or deletes it if Player downloaded it.
    Q_INVOKABLE void remove(const QString &id);
    // Also deletes a linked file, if it's in Player's own model folder.
    Q_INVOKABLE void erase(const QString &id);
    // Downloads the model that replaces this one, then removes the old
    // download. Linked files are never touched.
    Q_INVOKABLE void update(const QString &id);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void refresh();
signals:
    void preferredChanged();
    void changed();
    void transferred();
private:
    QNetworkAccessManager &network;
    const QString directory, helper;
    const ModelCatalog catalog;
    // "recommended", "faster" or the id of a specific model.
    QString choice, active, message, failure, directions, failed, replacing, announced;
    QStringList queue, inUse, reserved;
    QNetworkReply *reply = nullptr;
    WhisperProcess *probe = nullptr;
    std::unique_ptr<JobFolder> staging;
    std::unique_ptr<FinishedFiles::NewFile> part;
    QCryptographicHash hash{QCryptographicHash::Sha256};
    QString key(const QString &id) const;
    QString managedPath(const Model &model) const;
    bool managed(const Model &model) const;
    bool installed(const Model &model) const;
    bool locked(const QString &id) const { return inUse.contains(id) || reserved.contains(id); }
    // The linked file is a real one in Player's model folder, and no other
    // model uses it.
    bool housed(const Model &model) const;
    bool listed(const Model &model) const;
    // The older installed models this one would replace, newest first.
    QStringList predecessors(const Model &model) const;
    // The model to use for one offered today: itself, or an older one until
    // it's updated. A file that's missing or changed comes last.
    QString standIn(const QString &id) const;
    QString roleOf(const QString &id) const;
    void notify();
    void remember(const QString &id, const File &file, bool linked);
    bool discard(const Model &model, bool linkedToo = false);
    void drop(const QString &id, bool linkedToo);
    void finishUpdate();
    void stop(const QString &reason = {}, const QString &elsewhere = {});
    void nextDownload();
    void receive();
};
