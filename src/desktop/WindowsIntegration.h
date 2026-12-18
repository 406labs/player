#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <optional>

// Start menu, "Open with" and Default apps registration.
// It never changes default apps. Other platforms do nothing.
class WindowsIntegration final {
public:
    struct Locations {
        QString software;   // Registry root containing Classes and RegisteredApplications
        QString startMenu;  // Folder that receives Player.lnk
        QString executable; // This copy of player.exe
    };
    static Locations userLocations();
    // Shell suffixes, without ones that mostly name other kinds of files.
    static QStringList shellSuffixes();
    static QStringList videoDefaults() { return {".mp4", ".mkv", ".mov", ".webm", ".avi"}; }
    static QStringList audioDefaults() { return {".mp3", ".m4a", ".flac", ".ogg", ".wav"}; }
    // Existing Windows choices can point to Media for both movies and music.
    static constexpr const char *legacyProgId = "406labs.Player.Media";
    static constexpr const char *videoProgId = "406labs.Player.Video";
    static constexpr const char *audioProgId = "406labs.Player.Audio";
    static constexpr const char *thumbnailClass = "{AB17FB1D-CD56-441A-8252-7A4735EF87D9}";
    static constexpr const char *thumbnailSlot = "\\ShellEx\\{E357FCCD-A995-4576-B01F-234630154E96}";
    // Names Player's windows and media session. The Start menu shortcut carries the same ID,
    // which is how the shell finds Player's name and icon.
    static constexpr const char *appUserModelId = "406labs.Player";
    // Raise when install() writes something new, so existing registrations are rewritten.
    static constexpr const char *revision = "7";

    explicit WindowsIntegration(Locations locations);
    static bool supported();
    // Use a separate taskbar group for development windows. Leave installed shortcuts alone.
    static void identifyProcess(bool dev);
    // The AppUserModelID stored in a shortcut, or empty.
    static QString shortcutAppUserModelId(const QString &path);
    bool registered() const;
    QString settingsUrl() const;
    static std::optional<bool> chosenFor(const QString &extension);
    QString command() const;
    struct RegistryValue { QString key, name, data; };
    // Everything install() writes besides the shortcut, in order. The Windows Installer
    // package is generated from the same list, so both register Player identically.
    QList<RegistryValue> registryValues() const;
    // Run on each normal launch. Registers this copy unless another working copy is registered
    // under the current executable name, and rewrites missing or out-of-date entries.
    // An installed copy leaves registration to its package and only clears a per-user
    // registration whose copy is gone, which would otherwise hide the package's own.
    void ensure();
    bool install();
    bool remove();

private:
    QString classes() const { return where.software + "\\Classes"; }
    QString capabilities() const { return where.software + "\\406labs\\Player\\Capabilities"; }
    QString registeredApps() const { return where.software + "\\RegisteredApplications"; }
    QString applicationKey() const;
    // Where copies named player-qt.exe registered before the rename.
    QString legacyApplicationKey() const;
    QString progIdKey() const;
    QString openWithKey(const QString &suffix) const;
    QString shortcut() const;
    Locations where;
};
