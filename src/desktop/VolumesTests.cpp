#include "Volumes.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QTemporaryDir>
#include <algorithm>

#define CHECK(test) do { if (!(test)) { qCritical() << __LINE__ << #test; return 1; } } while (false)

static bool is(const Whereabouts &place, Whereabouts::State state, const QString &name = {}) {
    return place.state == state && place.volumeName == name;
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir dir;
    CHECK(dir.isValid());
    // Stand-in mount points inside the temporary folder.
    const auto base = QDir(dir.path()).absolutePath();
    const auto drive = base + "/Series-4TB", again = base + "/Series-4TB 1";
    const auto folder = drive + "/Show/Season 3";
    const Volume recorded{drive, "Series-4TB", "uuid:A"};

    CHECK(is(whereabouts(folder, recorded, {}), Whereabouts::Disconnected, "Series-4TB"));
    // Another drive took its mount point or drive letter.
    CHECK(is(whereabouts(folder, recorded, {{drive, "Backup", "uuid:B"}}), Whereabouts::Disconnected, "Series-4TB"));
    // The drive is back, but the folder isn't on it.
    CHECK(is(whereabouts(folder, recorded, {{drive, "Series-4TB", "uuid:A"}}), Whereabouts::Missing, "Series-4TB"));
    CHECK(is(whereabouts(folder, recorded, {{again, "Series-4TB", "uuid:A"}}), Whereabouts::Missing, "Series-4TB"));
    // The same drive, mounted somewhere else.
    CHECK(QDir().mkpath(again + "/Show/Season 3"));
    auto place = whereabouts(folder, recorded, {{again, "Series-4TB", "uuid:A"}});
    CHECK(place.state == Whereabouts::Present && place.folder == again + "/Show/Season 3");
    CHECK(QDir().mkpath(folder));
    place = whereabouts(folder, recorded, {});
    CHECK(place.state == Whereabouts::Present && place.folder == folder);
    // A mount point left behind empty belongs to the volume beneath it.
    const Volume beneath{base, "Disk", "uuid:C"};
    CHECK(onVolume(folder, recorded, recorded) && onVolume(base + "/Elsewhere", recorded, beneath));
    CHECK(onVolume(folder, {}, beneath) && !onVolume(folder, recorded, beneath));
    CHECK(is(whereabouts(folder, recorded, {beneath}, true), Whereabouts::Disconnected, "Series-4TB"));

    // Without an identifier, a volume is known by where it was mounted.
    const Volume share{base + "/Share", "Share", {}};
    CHECK(is(whereabouts(base + "/Share/Show", share, {}), Whereabouts::Disconnected, "Share"));
    CHECK(is(whereabouts(base + "/Share/Show", share, {{base + "/Share", "Share", "x"}}), Whereabouts::Missing, "Share"));

    // History from earlier versions names the usual mount points.
    qputenv("USER", "tester");
    CHECK(is(whereabouts("/Volumes/Old Drive/Show", {}, {}), Whereabouts::Disconnected, "Old Drive"));
    CHECK(is(whereabouts("/media/tester/Drive/Show", {}, {}), Whereabouts::Disconnected, "Drive"));
    CHECK(is(whereabouts("/media/Drive/Show", {}, {}), Whereabouts::Disconnected, "Drive"));
    CHECK(is(whereabouts("/run/media/tester/Drive/Show", {}, {}), Whereabouts::Disconnected, "Drive"));
    CHECK(is(whereabouts("/mnt/nas/Show", {}, {{"/mnt/nas", "nas", {}}}), Whereabouts::Missing, "nas"));
    CHECK(is(whereabouts("//nas/Series/Show", {}, {}), Whereabouts::Disconnected, "Series"));
    CHECK(is(whereabouts("Q:/Show", {}, {}), Whereabouts::Disconnected, "Q:"));
    CHECK(is(whereabouts("Q:/Show", {}, {{"Q:/", "Backup", {}}}), Whereabouts::Missing, "Backup"));
    // A missing folder on a mounted drive, such as C: on Windows.
    CHECK(whereabouts(base + "/Gone", {}, mountedVolumes()).state == Whereabouts::Missing);

    CHECK(Volume{}.toMap().isEmpty() && Volume::fromMap({}).isEmpty());
    const auto copy = Volume::fromMap(recorded.toMap());
    CHECK(copy.root == recorded.root && copy.name == recorded.name && copy.id == recorded.id);
    CHECK(!Volume::fromMap(share.toMap()).toMap().contains("id"));

    const auto here = volumeOf(base);
    CHECK(!here.isEmpty() && !here.name.isEmpty());
    const auto mounted = mountedVolumes();
    CHECK(std::any_of(mounted.cbegin(), mounted.cend(), [&](const Volume &volume) {
        return volume.root == here.root && volume.id == here.id;
    }));
    CHECK(!mountSignature().isEmpty() && mountSignature() == mountSignature());
    return 0;
}
