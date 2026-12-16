#pragma once

#include <QDate>
#include <QList>
#include <QString>
#include <QVariantList>

struct ReleaseNote {
    QString version;
    QDate date;
    // Each block is a map of its type (heading, item or text), its StyledText and its plain text.
    QVariantList blocks;

    // Reads RELEASES.md, which describes the subset of Markdown it uses.
    static QList<ReleaseNote> parse(const QByteArray &markdown);
    // Reads a page of GitHub's release list, leaving out drafts and how to install each release.
    static QList<ReleaseNote> published(const QByteArray &page);
    // The notes after previous, up to and including current, newest first. Stable users skip prereleases.
    static QList<ReleaseNote> between(const QList<ReleaseNote> &notes, const QString &previous,
                                      const QString &current, bool beta);
    // The maps WhatsNew.qml shows.
    static QVariantList rows(const QList<ReleaseNote> &notes);
};
