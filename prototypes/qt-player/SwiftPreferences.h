#pragma once
#include <QString>
class QSettings;

// Explicitly supplied copies only. Leave every pre-existing Qt key untouched.
bool importSwiftPreferences(const QString &copy, QSettings &destination);
int checkMigration(const QString &directory);
int migrateProfile(const QString &directory, bool rollback);
