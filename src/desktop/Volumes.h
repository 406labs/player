#pragma once
#include <QList>
#include <QString>
#include <QVariantMap>

// A video can be a link to a file somewhere else. What is saved about it goes by the file, and the episodes around it are
// those in the folder with the link. Both look at the file, so they can wait for its drive.

// The file behind a link, or the same path if it isn't one.
QString behindLink(const QString &path);
// Where the file is listed: its real folder, and the name it has there, which can be a link. Empty if nothing is there.
QString listedPath(const QString &path);

// The drive or share holding a History folder. Player remembers where it was
// mounted, its name and its identifier, never what is on it.
struct Volume {
    QString root, name, id;
    bool isEmpty() const { return root.isEmpty(); }
    QVariantMap toMap() const;
    static Volume fromMap(const QVariantMap &map);
};

// The mounted volume holding an existing path, or an empty one.
Volume volumeOf(const QString &path);
QList<Volume> mountedVolumes();
// Changes whenever a volume is mounted or unmounted. Cheap enough to poll.
QString mountSignature();
// An identifier that survives unmounting the volume, or empty when the system
// only has a number for this mount. Used to key playback records.
QString stableVolumeId(const QString &path);

// False when a folder under the recorded volume's mount point is a stale directory
// left on the volume beneath, such as an empty /mnt/drive. current is volumeOf(folder).
bool onVolume(const QString &folder, const Volume &recorded, const Volume &current);

struct Whereabouts {
    enum State { Present, Disconnected, Missing } state = Present;
    QString folder;     // Where the folder is now, when its volume came back at another mount point.
    QString volumeName; // The volume to connect.
};
// Where a History folder is now. A missing folder whose volume is not mounted
// is Disconnected. One on a mounted volume was moved, renamed or deleted.
// A stale folder exists but isn't on its volume.
Whereabouts whereabouts(const QString &folder, const Volume &recorded, const QList<Volume> &mounted, bool stale = false);
