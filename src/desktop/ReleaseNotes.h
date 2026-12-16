#pragma once

#include <QDate>
#include <QList>
#include <QObject>
#include <QVariant>

struct ReleaseNote {
    QString version;
    QDate date;
    // Each block is a map of its type (heading, item or text), its StyledText and its plain text.
    QVariantList blocks;

    // Reads RELEASES.md, which describes the subset of Markdown it uses.
    static QList<ReleaseNote> parse(const QByteArray &markdown);
    // Reads a page of GitHub's release list, leaving out drafts and how to install each release.
    static QList<ReleaseNote> published(const QByteArray &page);
    // The notes after previous, up to and including current. Without a previous
    // version only current's are known to be new. Stable users skip prereleases.
    static QList<ReleaseNote> between(const QList<ReleaseNote> &notes, const QString &previous,
                                      const QString &current, bool beta);
    // The maps WhatsNew.qml shows.
    static QVariantList rows(const QList<ReleaseNote> &notes);
};

// Decides whether this launch follows an update, and holds the notes to show for it.
class ReleaseNotes final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool pending READ pending NOTIFY changed)
    Q_PROPERTY(QVariantList updates READ updates CONSTANT)
    Q_PROPERTY(QVariantList all READ all CONSTANT)
public:
    // True if an earlier launch or an import left settings. Ask before this launch writes any.
    static bool profileExists();
    ReleaseNotes(const QByteArray &markdown, const QString &current, bool beta, bool existingProfile, bool headless);
    bool pending() const { return waiting; }
    QVariantList updates() const { return unread; }
    QVariantList all() const { return shipped; }
    // The notes were shown and closed. Until then, the next launch offers them again.
    Q_INVOKABLE void seen();
signals:
    void changed();
private:
    void remember();
    const QString current;
    const bool offline;
    bool waiting = false;
    QVariantList unread, shipped;
};
