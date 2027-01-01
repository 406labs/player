#include "PlaybackStore.h"
#include "Volumes.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QSettings>
#include <QTemporaryDir>

#define CHECK(test) do { if (!(test)) { qCritical() << __LINE__ << #test; return 1; } } while (false)

// QFile::link makes a shortcut on Windows. A real link needs an administrator or Developer Mode there. Windows also has to
// know if it leads to a folder (/D). A junction (/J) always does, and everyone can make one.
static bool link(const QString &target, const QString &path, const char *kind = nullptr) {
#ifdef Q_OS_WIN
    QStringList command{"/c", "mklink"};
    if (kind) command << kind;
    return QProcess::execute("cmd", command << QDir::toNativeSeparators(path) << QDir::toNativeSeparators(target)) == 0;
#else
    Q_UNUSED(kind);
    return QFile::link(target, path);
#endif
}

static bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QFile::WriteOnly) && file.write(contents) == contents.size();
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir temp;
    CHECK(temp.isValid());
    app.setOrganizationName("406labs");
    app.setApplicationName("Temporary");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temp.path());

    const QDir base(QFileInfo(temp.path()).canonicalFilePath());
    CHECK(base.mkpath("Show") && base.mkpath("Store"));
    const auto first = base.filePath("Show/1.mkv"), stored = base.filePath("Store/Other.mkv"), linked = base.filePath("Show/2.mkv");
    CHECK(write(first, "one") && write(stored, "another"));
    CHECK(listedPath(first) == first && behindLink(first) == first);
    CHECK(listedPath(base.filePath("Show/../Show/1.mkv")) == first && listedPath(base.filePath("Show/3.mkv")).isEmpty());

#ifdef Q_OS_WIN
    // Qt doesn't look behind a junction. So its episodes stay in that folder, with the progress of the real ones.
    const auto junction = base.filePath("Junction");
    CHECK(link(base.filePath("Show"), junction, "/J"));
    CHECK(listedPath(junction + "/1.mkv") == junction + "/1.mkv");
    CHECK(PlaybackStore::identity(junction + "/1.mkv") == PlaybackStore::identity(first));
#endif

    if (!link(stored, linked)) {
        qInfo("SKIP links, because this computer makes none");
        return 0;
    }
    // A linked folder has the same episodes as the real one.
    const auto way = base.filePath("Way");
    CHECK(link(base.filePath("Show"), way, "/D"));
    CHECK(listedPath(way + "/1.mkv") == first);
    // A linked file is an episode of the folder with the link, whichever way leads there.
    CHECK(listedPath(linked) == linked && behindLink(linked) == stored);
    CHECK(listedPath(way + "/2.mkv") == linked && behindLink(way + "/2.mkv") == stored);
#ifdef Q_OS_WIN
    CHECK(listedPath(junction + "/2.mkv") == junction + "/2.mkv" && behindLink(junction + "/2.mkv") == stored);
#endif
    CHECK(QFileInfo(behindLink(linked)).size() == 7);
    // One to a neighbor, over another link.
    const auto again = base.filePath("Show/4.mkv");
    CHECK(link(linked, again) && listedPath(again) == again && behindLink(again) == stored);

    // macOS and Qt can write the same name differently.
    const auto composed = QString::fromUtf8("Caf\u00e9.mkv"), separate = QString::fromUtf8("Cafe\u0301.mkv");
    CHECK(link(stored, base.filePath(composed)));
    const auto names = QDir(base.path()).entryList(QDir::Files);
    CHECK(names.contains(composed) && listedPath(base.filePath(composed)) == base.filePath(composed));
#ifdef Q_OS_MACOS
    CHECK(listedPath(base.filePath(separate)) == base.filePath(composed));
#endif

    // Progress belongs to the file, under every name.
    PlaybackStore store;
    auto record = store.load(stored);
    record.updateProgress(30, 100);
    CHECK(store.save(stored, record) && store.load(linked).position == 30 && store.load(again).position == 30);
    CHECK(PlaybackStore::identity(linked) == PlaybackStore::identity(stored) && PlaybackStore::identity(linked) != PlaybackStore::identity(first));
    CHECK(store.load(first).position == 0);
    // So does what the earliest versions saved by its path.
    const auto older = base.filePath("Store/Older.mkv"), olderLink = base.filePath("Show/5.mkv");
    CHECK(write(older, "old") && link(older, olderLink));
    QSettings().setValue("resume/" + QString::fromLatin1(QCryptographicHash::hash(older.toUtf8(), QCryptographicHash::Sha256).toHex()), 12.);
    CHECK(store.load(older).resumePosition() == 12 && store.load(olderLink).resumePosition() == 12);

    // A link whose file is gone leads to nothing that Player could open, and has no progress. Windows still tells where the
    // file was, the others don't.
    CHECK(QFile::remove(older));
    CHECK(!QFileInfo(behindLink(olderLink)).isFile());
    CHECK(store.load(olderLink).position == 0);

#ifdef Q_OS_WIN
    // QTemporaryDir can't remove links to folders.
    QDir().rmdir(way);
    QDir().rmdir(junction);
#endif
    return 0;
}
