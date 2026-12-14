#pragma once

#include <QObject>
#include <QString>
#include <QStringList>

// Opt-in, per-user Start menu entry and "Open with" registration for the portable
// Windows build. It never changes default apps. Other platforms report unsupported.
class WindowsIntegration final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool supported READ supported CONSTANT)
    Q_PROPERTY(bool registered READ registered NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
public:
    struct Locations {
        QString classes;    // HKCU subkey that holds Applications\<exe>
        QString startMenu;  // Folder that receives Player.lnk
        QString executable; // This copy of player-qt.exe
    };
    static Locations userLocations();
    // Shell suffixes, without ones that mostly name other kinds of files.
    static QStringList shellSuffixes();
    // Listed under each suffix's OpenWithProgids. It never becomes a default.
    static constexpr const char *progId = "406labs.Player.Media";

    explicit WindowsIntegration(Locations locations, QObject *parent = nullptr);
    static bool supported();
    bool registered() const;
    QString error() const { return failure; }
    QString command() const;
    Q_INVOKABLE void install();
    Q_INVOKABLE void remove();
    // Points the registration at this copy when the registered one was moved or deleted.
    void refresh();
signals:
    void changed();
private:
    QString applicationKey() const;
    QString progIdKey() const;
    QString openWithKey(const QString &suffix) const;
    bool unregister();
    QString shortcut() const;
    void finish(const QString &problem);
    Locations where;
    QString failure;
};
