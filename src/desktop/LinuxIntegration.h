#pragma once

#include <QObject>
#include <QStringList>

// Adds an AppImage to the user's app menu, so it can also be the default player. The DEB
// installs the same files system-wide. Everywhere else this is unavailable and does nothing.
class LinuxIntegration final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool installed READ installed NOTIFY changed)
    Q_PROPERTY(bool leftover READ leftover NOTIFY changed)
    Q_PROPERTY(bool offered READ offered NOTIFY changed)
public:
    struct Locations {
        QString image;     // The running .AppImage file
        QString resources; // Folder with the desktop entry, icon and Files extension
        QString data;      // Usually ~/.local/share
        QStringList system; // Data folders that packages install to
        QString defaults;  // Usually ~/.config/mimeapps.list
        bool unpacked = false; // Started without FUSE, so the menu must do the same
    };
    static QString desktopId();
    static Locations userLocations();
    explicit LinuxIntegration(Locations locations) : where(std::move(locations)) {}
    // False when a package or the user already provides this desktop entry.
    bool available() const;
    bool installed() const;
    // An AppImage's launcher outranks the one from a package installed later.
    bool leftover() const;
    bool offered() const;
    // Run on each normal launch. Follows an AppImage that moved and refreshes files after an
    // update. Leaves another working copy registered. Clears an unchanged leftover whose file is gone.
    void ensure();
    Q_INVOKABLE bool install();
    Q_INVOKABLE bool remove();
    Q_INVOKABLE void dismiss(bool permanently);
signals:
    void changed();
private:
    // The launcher runs this link. xdg-mime can't read a launcher whose path has spaces,
    // and browsers save a second download as "Player (1).AppImage".
    QString link() const { return where.data + "/" + desktopId() + "/player"; }
    QString launcher() const { return where.data + "/applications/" + desktopId() + ".desktop"; }
    QString icon() const { return where.data + "/icons/hicolor/512x512/apps/" + desktopId() + ".png"; }
    QString extension() const { return where.data + "/nautilus-python/extensions/player_emblem.py"; }
    bool ours() const;
    bool packaged() const;
    bool unchanged(const QString &path) const;
    bool put(const QString &path, const QByteArray &data);
    bool discard();
    bool listedElsewhere() const;
    Locations where;
};
