#pragma once
#include <QString>
#include <functional>
class QObject;
class QTemporaryDir;
struct QtRelease;

namespace UpdateInstall {
QString directoryTemplate();
void start(QObject *owner, QTemporaryDir &stage, const QString &archive, const QtRelease &release,
           std::function<void(QString)> done);
}
