#pragma once

#include <QByteArray>
#include <QString>

// The user's SubDL key in the operating system's credential store. No secrets go in
// QSettings or command lines.
namespace SubtitleStore {
#if !defined(Q_OS_MACOS) && !defined(Q_OS_WIN)
bool secretToolAvailable();
#endif
bool load(QByteArray &key);
// An empty key removes the saved one.
bool save(const QByteArray &key);
// Deletes the OpenSubtitles key and login that versions up to 1.10 saved, and nothing else.
// It never asks to unlock the store. False means it couldn't yet, so try again later.
bool forgetOpenSubtitles();

// One credential of one edition. Only the functions above and the store's tests use these.
enum class Service { SubDL, OpenSubtitles };
enum class Found { Yes, No, Failed };
Found read(const QString &credential, Service service, QByteArray &data);
bool write(const QString &credential, Service service, const QByteArray &data);
bool forget(const QString &credential, Service service);
}
