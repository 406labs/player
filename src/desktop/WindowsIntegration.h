#pragma once

#include <QList>
#include <QString>
#include <QStringList>

// Per-user Start menu entry and "Open with" registration for the portable Windows build.
// It never changes default apps. Other platforms do nothing.
class WindowsIntegration final {
public:
    struct Locations {
        QString classes;    // HKCU subkey that holds Applications\<exe> and the ProgID
        QString startMenu;  // Folder that receives Player.lnk
        QString executable; // This copy of player.exe
    };
    static Locations userLocations();
    // Shell suffixes, without ones that mostly name other kinds of files.
    static QStringList shellSuffixes();
    // Listed under each suffix's OpenWithProgids. It never becomes a default.
    static constexpr const char *progId = "406labs.Player.Media";
    // Names Player's windows and media session. The Start menu shortcut carries the same ID,
    // which is how the shell finds Player's name and icon.
    static constexpr const char *appUserModelId = "406labs.Player";
    // Raise when install() writes something new, so existing registrations are rewritten.
    static constexpr const char *revision = "3";

    explicit WindowsIntegration(Locations locations);
    static bool supported();
    // Run before the first window opens.
    static void identifyProcess();
    // The AppUserModelID stored in a shortcut, or empty.
    static QString shortcutAppUserModelId(const QString &path);
    bool registered() const;
    QString command() const;
    struct RegistryValue { QString key, name, data; };
    // Everything install() writes besides the shortcut, in order. The Windows Installer
    // package is generated from the same list, so both register Player identically.
    QList<RegistryValue> registryValues() const;
    // Run on each normal launch. Registers this copy unless another working copy is registered
    // by the same or a newer version, and rewrites the entries only when missing or out of date.
    // An installed copy leaves registration to its package and only clears a per-user
    // registration whose copy is gone, which would otherwise hide the package's own.
    void ensure();
    bool install();
    bool remove();

private:
    QString applicationKey() const;
    // Where copies named player-qt.exe registered before the rename.
    QString legacyApplicationKey() const;
    QString progIdKey() const;
    QString openWithKey(const QString &suffix) const;
    QString shortcut() const;
    Locations where;
};
