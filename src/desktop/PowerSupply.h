#pragma once
#include <QDir>
#include <QFile>

// Reads a Linux power_supply tree such as /sys/class/power_supply. The tree also
// lists wireless mice, keyboards and headsets, whose batteries discharge while
// the computer is plugged in, and USB supplies that power a device. Neither says
// how the computer is powered, so device-scoped entries are skipped. Any other
// connected charger means the computer is not running on battery.
inline bool linuxOnBattery(const QString &root) {
    const QDir sources(root);
    const auto read = [&sources](const QString &entry, const char *name) {
        QFile file(sources.filePath(entry + '/' + name));
        return file.open(QIODevice::ReadOnly) ? QString::fromLatin1(file.readLine()).trimmed() : QString();
    };
    bool discharging = false;
    for (const auto &entry : sources.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (read(entry, "scope") == "Device") continue;
        const auto type = read(entry, "type");
        if (type == "Mains" || type.startsWith("USB")) {
            if (read(entry, "online") == "1") return false;
        } else if (type == "Battery" && read(entry, "status") == "Discharging") {
            discharging = true;
        }
    }
    return discharging;
}
