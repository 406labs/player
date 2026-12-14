#pragma once

#include <QString>
#include <QStringList>

// Per-user Start menu entry and "Open with" registration for the portable Windows build.
// It never changes default apps. Other platforms do nothing.
class WindowsIntegration final {
public:
    struct Locations {
        QString classes;    // HKCU subkey that holds Applications\<exe> and the ProgID
        QString startMenu;  // Folder that receives Player.lnk
        QString executable; // This copy of player-qt.exe
    };
    static Locations userLocations();
    // Shell suffixes, without ones that mostly name other kinds of files.
    static QStringList shellSuffixes();
    // Listed under each suffix's OpenWithProgids. It never becomes a default.
    static constexpr const char *progId = "406labs.Player.Media";
    // Raise when install() writes something new, so existing registrations are rewritten.
    static constexpr const char *revision = "1";

    explicit WindowsIntegration(Locations locations);
    static bool supported();
    bool registered() const;
    QString command() const;
    // Run on each normal launch. Registers this copy unless another working copy is
    // registered, and rewrites the entries only when they are missing or out of date.
    void ensure();
    bool install();
    bool remove();

private:
    QString applicationKey() const;
    QString progIdKey() const;
    QString openWithKey(const QString &suffix) const;
    QString shortcut() const;
    Locations where;
};
