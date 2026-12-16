#include "ReleaseNotes.h"
#include "Updates.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QRegularExpression>
#include <QSettings>
#include <algorithm>

namespace {
constexpr auto lastVersion = "updates/lastVersion";

QVariantMap block(const QString &type, const QString &markdown) {
    static const QRegularExpression link(R"(\[([^\]]+)\]\((https://[^)\s]+)\))"), bold(R"(\*\*([^*]+)\*\*)"), code("`([^`]+)`");
    auto plain = markdown, styled = markdown.toHtmlEscaped();
    plain.replace(link, "\\1").replace(bold, "\\1").replace(code, "\\1");
    styled.replace(link, "<a href=\"\\2\">\\1</a>").replace(bold, "<b>\\1</b>").replace(code, "\\1");
    return {{"type", type}, {"styled", styled}, {"plain", plain}};
}
}

QList<ReleaseNote> ReleaseNote::parse(const QByteArray &markdown) {
    static const QRegularExpression title(R"(\A## (\S+) \((\d{4}-\d{2}-\d{2})\)\z)");
    QList<ReleaseNote> notes;
    QString type, text;
    const auto finish = [&] {
        if (!text.isEmpty() && !notes.isEmpty()) notes.last().blocks.append(block(type, text));
        text.clear();
    };
    for (const auto &raw : QString::fromUtf8(markdown).split('\n')) {
        const auto line = raw.trimmed();
        const auto match = title.match(line);
        if (match.hasMatch()) {
            finish();
            notes.append({match.captured(1), QDate::fromString(match.captured(2), Qt::ISODate), {}});
        } else if (line.isEmpty()) {
            finish();
        } else if (line.startsWith("### ")) {
            finish();
            type = "heading";
            text = line.mid(4);
            finish();
        } else if (line.startsWith("- ")) {
            finish();
            type = "item";
            text = line.mid(2);
        } else if (text.isEmpty()) {
            type = "text";
            text = line;
        } else {
            text += ' ' + line;
        }
    }
    finish();
    return notes;
}

QVariantList ReleaseNote::rows(const QList<ReleaseNote> &notes) {
    QVariantList result;
    for (const auto &note : notes)
        result.append(QVariantMap{{"version", note.version},
            {"date", QLocale().toString(note.date, QLocale::LongFormat)}, {"blocks", note.blocks},
            {"url", "https://github.com/406labs/player/releases/tag/v" + note.version}});
    return result;
}

QList<ReleaseNote> ReleaseNote::published(const QByteArray &page) {
    static const QRegularExpression heading(R"(\A#{1,6} +(.+)\z)");
    static const QRegularExpression setup(R"(\A(Install|Upgrad|Download|Choose a (download|package)))", QRegularExpression::CaseInsensitiveOption);
    // Release pages can hold tables, quotes, images, HTML and code fences. The view shows none of them.
    static const QRegularExpression unsupported(R"(\A(\||>|<|!\[|```|---))");
    QList<ReleaseNote> notes;
    for (const auto entry : QJsonDocument::fromJson(page).array()) {
        const auto row = entry.toObject();
        const auto tag = row["tag_name"].toString();
        const auto version = tag.mid(1);
        if (row["draft"].toBool(true) || !tag.startsWith('v')
            || row["prerelease"].toBool() != version.contains('-')) continue;
        QString body;
        bool skipping = false;
        for (const auto &raw : row["body"].toString().split('\n')) {
            auto line = raw.trimmed();
            const auto match = heading.match(line);
            if (match.hasMatch()) {
                skipping = setup.match(match.captured(1)).hasMatch();
                line = "### " + match.captured(1);
            } else if (line.startsWith("* ")) {
                line = "- " + line.mid(2);
            }
            if (!skipping && !unsupported.match(line).hasMatch()) body += line + '\n';
        }
        const auto date = QDateTime::fromString(row["published_at"].toString(), Qt::ISODate).date();
        notes += parse(QString("## %1 (%2)\n%3").arg(version, date.toString(Qt::ISODate), body).toUtf8());
    }
    return notes;
}

QList<ReleaseNote> ReleaseNote::between(const QList<ReleaseNote> &notes, const QString &previous,
                                        const QString &current, bool beta) {
    QList<ReleaseNote> result;
    for (const auto &note : notes) {
        const bool skipped = !previous.isEmpty() && (beta || !note.version.contains('-'))
            && QtRelease::newer(note.version, previous) && QtRelease::newer(current, note.version);
        if (note.version == current || skipped) result.append(note);
    }
    std::sort(result.begin(), result.end(), [](const ReleaseNote &a, const ReleaseNote &b) {
        return QtRelease::newer(a.version, b.version);
    });
    return result;
}

bool ReleaseNotes::profileExists() {
    QSettings settings;
    settings.setFallbacksEnabled(false);
    return !settings.allKeys().isEmpty();
}

ReleaseNotes::ReleaseNotes(const QByteArray &markdown, const QString &current, bool beta, bool existingProfile, bool headless)
    : current(current), offline(headless) {
    const auto notes = ReleaseNote::parse(markdown);
    shipped = ReleaseNote::rows(notes);
    if (offline) return;
    auto previous = QSettings().value(lastVersion).toString();
    if (previous == current) return;
    // Releases before this feature never stored a version, so an existing
    // profile without one was updated from a version nobody can name.
    const bool known = QtRelease::newer(previous, "0.0.0-beta.1");
    if (!known) previous.clear();
    if (known ? QtRelease::newer(current, previous) : existingProfile)
        unread = ReleaseNote::rows(ReleaseNote::between(notes, previous, current, beta));
    waiting = !unread.isEmpty();
    if (!waiting) remember();
}

void ReleaseNotes::remember() { QSettings().setValue(lastVersion, current); }

void ReleaseNotes::seen() {
    if (!waiting) return;
    waiting = false;
    remember();
    emit changed();
}
