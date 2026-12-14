#pragma once
#include <QString>
class QSettings;

// Leave every pre-existing Qt key untouched.
#ifdef Q_OS_LINUX
constexpr bool gtkProfile = true;
#else
constexpr bool gtkProfile = false;
#endif
bool importSwiftPreferences(const QString &copy, QSettings &destination, bool linuxProfile = gtkProfile);
int checkMigration(const QString &directory);
int migrateProfile(const QString &directory, bool rollback, bool noPreferences = false);

struct LegacyProfile {
    QString data, preferences;
    static LegacyProfile installed();
    bool available() const;
};
bool shouldOfferImport(const LegacyProfile &profile);
int importInstalledProfile(const LegacyProfile &profile);
bool recoverInterruptedImport();
