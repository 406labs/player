#pragma once

#include <QByteArray>

// One app-specific OS credential. No secrets go in QSettings or command lines.
namespace SubtitleStore {
bool load(QByteArray &data);
bool save(const QByteArray &data);
}
