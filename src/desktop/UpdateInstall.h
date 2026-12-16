#pragma once
#include <QString>
#include <functional>
class QObject;
class QTemporaryDir;
struct QtRelease;

namespace UpdateInstall {
// Call at startup. Only the AppImage that Player started from is replaced.
void rememberImage();
QString directoryTemplate();
void start(QObject *owner, QTemporaryDir &stage, const QString &archive, const QtRelease &release,
           std::function<void(QString)> done);
}
