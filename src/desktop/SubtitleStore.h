#pragma once

#include <QByteArray>
#include <QString>

class QSettings;
#ifdef Q_OS_MACOS
struct __SecKeychain;
#endif

// The user's SubDL key in the operating system's credential store. No secrets go in
// QSettings or command lines.
namespace SubtitleStore {
#if !defined(Q_OS_MACOS) && !defined(Q_OS_WIN)
bool secretToolAvailable();
#endif
bool load(QByteArray &key);
// An empty key removes the saved one.
bool save(const QByteArray &key);
// Deletes the OpenSubtitles key and login that versions up to 1.10 and the original Mac app
// saved, and gives the SubDL key 1.11.0 saved in the Keychain a readable name. It never asks to
// unlock the store or for permission. False means something has to wait, so try again later.
bool tidy();
// Whether this edition still has to do that, and that it did.
bool tidyDue(const QSettings &settings);
void setTidied(QSettings &settings);

// One credential of one edition. Only the functions above and the store's tests use these.
enum class Service { SubDL, OpenSubtitles };
enum class Found { Yes, No, Failed };
Found read(const QString &credential, Service service, QByteArray &data);
bool write(const QString &credential, Service service, const QByteArray &data);
bool forget(const QString &credential, Service service);
#ifdef Q_OS_MACOS
// Keeps the tests to a keychain of their own, away from the user's.
void useKeychain(__SecKeychain *keychain);
#endif
}
