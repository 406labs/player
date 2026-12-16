#include "ReleaseNotes.h"
#include "Updates.h"
#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSettings>
#include <QTemporaryDir>
#include <algorithm>

#define CHECK(condition) do { if (!(condition)) { qCritical("Failed at %d: %s", __LINE__, #condition); return 1; } } while (0)

static const QByteArray markdown = R"(# Title

Guidance before the first version is never shown.

## 1.5.0-beta.1 (2027-01-06)

- Later

## 1.4.0 (2027-01-05)

Wrapped
paragraph & <tag>

### Heading

- **Bold** `code` [link](https://example.org/a_b)
- Second

## 1.4.0-rc.1 (2027-01-04)

- Candidate

## 1.4.0-beta.2 (2027-01-03)

- Beta

## 1.3.0 (2027-01-02)

- Three

## 1.2.0 (2027-01-01)

- Two
)";

static QStringList versions(const QList<ReleaseNote> &notes) {
    QStringList result;
    for (const auto &note : notes) result << note.version;
    return result;
}

static QStringList versions(const QVariantList &notes) {
    QStringList result;
    for (const auto &note : notes) result << note.toMap()["version"].toString();
    return result;
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    app.setOrganizationName("PlayerReleaseNotesTests");
    app.setApplicationName("PlayerReleaseNotesTests");
    QTemporaryDir profile;
    CHECK(profile.isValid());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, profile.path());

    const auto notes = ReleaseNote::parse(markdown);
    CHECK(notes.size() == 6);
    CHECK(notes[1].version == "1.4.0" && notes[1].date == QDate(2027, 1, 5) && notes[1].blocks.size() == 4);
    const auto block = [&](int index) { return notes[1].blocks[index].toMap(); };
    CHECK(block(0)["type"] == "text" && block(0)["plain"] == "Wrapped paragraph & <tag>");
    CHECK(block(0)["styled"] == "Wrapped paragraph &amp; &lt;tag&gt;");
    CHECK(block(1)["type"] == "heading" && block(1)["plain"] == "Heading");
    CHECK(block(2)["type"] == "item" && block(2)["plain"] == "Bold code link");
    CHECK(block(2)["styled"] == "<b>Bold</b> code <a href=\"https://example.org/a_b\">link</a>");
    auto windows = markdown;
    CHECK(ReleaseNote::parse(windows.replace("\n", "\r\n")).size() == 6);

    const auto between = [&](const char *previous, const char *current, bool beta) {
        return versions(ReleaseNote::between(notes, previous, current, beta));
    };
    CHECK(between("1.2.0", "1.4.0", false) == QStringList({"1.4.0", "1.3.0"}));
    CHECK(between("1.1.0", "1.4.0", false) == QStringList({"1.4.0", "1.3.0", "1.2.0"}));
    CHECK(between("1.2.0", "1.4.0", true) == QStringList({"1.4.0", "1.4.0-rc.1", "1.4.0-beta.2", "1.3.0"}));
    CHECK(between("1.4.0-beta.2", "1.4.0", true) == QStringList({"1.4.0", "1.4.0-rc.1"}));
    CHECK(between("1.4.0-beta.2", "1.4.0", false) == QStringList({"1.4.0"}));
    // A prerelease installed by hand on the stable channel still shows its own notes.
    CHECK(between("1.2.0", "1.4.0-rc.1", false) == QStringList({"1.4.0-rc.1", "1.3.0"}));
    CHECK(between("", "1.4.0", true) == QStringList({"1.4.0"}));
    // Order comes from the versions, not from the file.
    auto reversed = notes;
    std::reverse(reversed.begin(), reversed.end());
    CHECK(versions(ReleaseNote::between(reversed, "1.2.0", "1.4.0", false)) == QStringList({"1.4.0", "1.3.0"}));

    // GitHub's pages are written by hand, so keep what the view can show and drop the install steps.
    const QString body = "> [!IMPORTANT]\r\n> Quote\r\n\r\n## What changed\r\n\r\n* **One**\r\n- Two <img src=x>\r\n\r\n"
        "## 9.9.9 (2030-01-01)\r\n\r\n### Install or update\r\n\r\nRun it.\r\n\r\n| a | b |\r\n\r\n### Known issue\r\n\r\nText\r\n| a |\r\n";
    const auto release = [&](const char *tag, bool draft, bool prerelease) {
        return QJsonObject{{"tag_name", tag}, {"draft", draft}, {"prerelease", prerelease},
                           {"published_at", "2027-01-05T10:00:00Z"}, {"body", body}};
    };
    const auto online = ReleaseNote::published(QJsonDocument(QJsonArray{release("v1.5.0", true, false),
        release("v1.4.0", false, false), release("v1.4.0-rc.1", false, true), release("v1.3.0", false, true),
        release("qt-v1.2.0", false, false)}).toJson());
    CHECK(versions(online) == QStringList({"1.4.0", "1.4.0-rc.1"}) && online[0].date == QDate(2027, 1, 5));
    QStringList plain;
    for (const auto &entry : online[0].blocks) plain << entry.toMap()["plain"].toString();
    CHECK(plain == QStringList({"What changed", "One", "Two <img src=x>", "9.9.9 (2030-01-01)", "Known issue", "Text"}));
    CHECK(online[0].blocks[2].toMap()["styled"] == "Two &lt;img src=x&gt;");
    CHECK(ReleaseNote::published("{}").isEmpty() && ReleaseNote::published("not json").isEmpty());

    const auto stored = [] { return QSettings().value("updates/lastVersion").toString(); };
    const auto launch = [&](const char *current, bool headless = false, bool beta = false) {
        return ReleaseNotes(markdown, current, beta, ReleaseNotes::profileExists(), headless);
    };
    CHECK(!ReleaseNotes::profileExists());
    {   // Headless runs neither show the notes nor save the version.
        const ReleaseNotes headless(markdown, "1.3.0", false, true, true);
        CHECK(!headless.pending() && stored().isEmpty() && headless.all().size() == 6);
    }
    {   // A fresh install starts quietly, and so does the same version afterwards.
        CHECK(!launch("1.2.0").pending() && stored() == "1.2.0");
        CHECK(!launch("1.2.0").pending());
    }
    {   // The notes stay pending across launches until they have been read, then never return.
        CHECK(launch("1.3.0").pending() && stored() == "1.2.0");
        auto updated = launch("1.4.0");
        CHECK(updated.pending() && versions(updated.updates()) == QStringList({"1.4.0", "1.3.0"}));
        const auto first = updated.updates().first().toMap();
        CHECK(first["url"] == "https://github.com/406labs/player/releases/tag/v1.4.0" && !first["date"].toString().isEmpty());
        int changes = 0;
        QObject::connect(&updated, &ReleaseNotes::changed, &app, [&] { ++changes; });
        updated.seen();
        updated.seen();
        CHECK(changes == 1 && !updated.pending() && stored() == "1.4.0");
        CHECK(!launch("1.4.0").pending());
    }
    {   // A downgrade is quiet. Updating from there shows what changed since.
        CHECK(!launch("1.3.0").pending() && stored() == "1.3.0");
        CHECK(versions(launch("1.4.0").updates()) == QStringList({"1.4.0"}));
        CHECK(launch("1.4.0", false, true).updates().size() == 3);
    }
    {   // A version that shipped without notes is recorded without an empty view.
        CHECK(!launch("1.3.1").pending() && stored() == "1.3.1");
    }
    for (const auto *unknown : {"", "not a version"}) {
        // Existing settings but no usable version: an update from before versions were stored.
        QSettings().setValue("updates/lastVersion", unknown);
        QSettings().setValue("history/recent", "[]");
        auto updated = launch("1.4.0");
        CHECK(updated.pending() && versions(updated.updates()) == QStringList({"1.4.0"}));
    }

    // The notes Player ships: this version has an entry, newest first, in Markdown the view can show.
    QFile file(app.arguments().value(1));
    CHECK(file.open(QIODevice::ReadOnly));
    const auto shipped = ReleaseNote::parse(file.readAll());
    if (!versions(shipped).contains(Updates::version())) {
        qCritical().noquote() << "Add a section for" << Updates::version() << "to RELEASES.md";
        return 1;
    }
    for (int i = 0; i < shipped.size(); ++i) {
        CHECK(shipped[i].date.isValid() && !shipped[i].blocks.isEmpty());
        CHECK(i == 0 || QtRelease::newer(shipped[i - 1].version, shipped[i].version));
        for (const auto &row : shipped[i].blocks) {
            const auto text = row.toMap()["plain"].toString();
            static const QRegularExpression unsupported(R"(\]\(|\*\*|`|\||^(#|>|\*|\d+\.) ?)");
            if (!text.contains(unsupported)) continue;
            qCritical().noquote() << "Unsupported Markdown in" << shipped[i].version << text;
            return 1;
        }
    }
    return 0;
}
