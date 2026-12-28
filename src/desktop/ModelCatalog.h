#pragma once
#include <QJsonObject>
#include <QStringList>
#include <QUrl>

// Everything Player knows about a speech, translation or language model. To change
// models, add an entry and point the old one at it with replacedBy. Never
// give a released id a different file: people who already have the old one
// would lose it. See "Changing models" in README.md.
struct ModelCatalog {
    struct Model {
        QString id, name, detail;
        QUrl url;
        qint64 bytes = 0;
        QByteArray sha;
        // The kind of model the helper recognizes in a file. Different
        // versions of the same weights share it. Without one, only the
        // checksum says what a file is, and no helper has to look at it.
        QString family;
        // Sent to the helper with every job.
        QJsonObject tuning;
        QStringList unsupported; // Spoken languages.
        // Set on a model that's no longer offered. It keeps working for
        // people who have it.
        QString replacedBy;
        qint64 memory = 0; // Peak while it runs, for the warning before a job.
        bool detector = false;
        bool exact = false; // Only the published file will do.
    };

    QString area; // Prefix for saved settings.
    QList<Model> models;
    // Settings store these choices by name, so each version of Player can
    // decide which model they mean.
    QString recommended, faster;

    const Model *find(const QString &id) const;
    // The model offered today in place of this one, or the model itself.
    const Model *latest(const QString &id) const;

    static ModelCatalog speech();
    static ModelCatalog translation();
    static ModelCatalog languages();
};
