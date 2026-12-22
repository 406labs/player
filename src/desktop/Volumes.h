#pragma once
#include <QList>
#include <QString>
#include <QVariantMap>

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

struct Whereabouts {
    enum State { Present, Disconnected, Missing } state = Present;
    QString folder;     // Where the folder is now, when its volume came back at another mount point.
    QString volumeName; // The volume to connect.
};
// Where a History folder is now. A missing folder whose volume is not mounted
// is Disconnected. One on a mounted volume was moved, renamed or deleted.
Whereabouts whereabouts(const QString &folder, const Volume &recorded, const QList<Volume> &mounted);
