#pragma once

#include <QByteArray>

// One app-specific OS credential. No secrets go in QSettings or command lines.
namespace SubtitleStore {
#if !defined(Q_OS_MACOS) && !defined(Q_OS_WIN)
bool secretToolAvailable();
#endif
#ifdef Q_OS_MACOS
// Read-only fallback. An empty result means no original account was found.
bool loadPlayer(QByteArray &data);
#endif
bool load(QByteArray &data);
bool save(const QByteArray &data);
}
