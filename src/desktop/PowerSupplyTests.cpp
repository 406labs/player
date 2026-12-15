#include "PowerSupply.h"
#include <QDebug>
#include <QTemporaryDir>
#define CHECK(test) do { if (!(test)) { qCritical() << __LINE__ << #test; return 1; } } while (false)

static bool supply(const QTemporaryDir &root, const QString &name, std::initializer_list<std::pair<const char *, const char *>> values) {
    const QDir dir(root.filePath(name));
    if (!dir.mkpath(".")) return false;
    for (const auto &[key, value] : values) {
        QFile file(dir.filePath(key));
        if (!file.open(QIODevice::WriteOnly) || file.write(QByteArray(value) + '\n') < 0) return false;
    }
    return true;
}

int main() {
    {
        QTemporaryDir empty;
        CHECK(empty.isValid() && !linuxOnBattery(empty.path()));
        CHECK(!linuxOnBattery(empty.filePath("missing")));
    }
    {
        // A desktop with a wireless mouse stays on AC.
        QTemporaryDir root;
        CHECK(supply(root, "hidpp_battery_0", {{"type", "Battery"}, {"scope", "Device"}, {"status", "Discharging"}}));
        CHECK(!linuxOnBattery(root.path()));
    }
    {
        QTemporaryDir root;
        CHECK(supply(root, "AC", {{"type", "Mains"}, {"online", "0"}}));
        CHECK(supply(root, "BAT0", {{"type", "Battery"}, {"scope", "System"}, {"status", "Discharging"}}));
        CHECK(linuxOnBattery(root.path()));
        CHECK(supply(root, "AC", {{"online", "1"}}));
        CHECK(!linuxOnBattery(root.path()));
    }
    {
        // Many laptop batteries omit scope. A USB-C charger counts as AC.
        QTemporaryDir root;
        CHECK(supply(root, "BAT1", {{"type", "Battery"}, {"status", "Discharging"}}));
        CHECK(linuxOnBattery(root.path()));
        CHECK(supply(root, "ucsi-source-psy-USBC000:001", {{"type", "USB"}, {"online", "1"}}));
        CHECK(!linuxOnBattery(root.path()));
    }
    {
        // A USB supply that powers a device says nothing about the computer's own power.
        QTemporaryDir root;
        CHECK(supply(root, "BAT0", {{"type", "Battery"}, {"scope", "System"}, {"status", "Discharging"}}));
        CHECK(supply(root, "usb", {{"type", "USB"}, {"scope", "Device"}, {"online", "1"}}));
        CHECK(linuxOnBattery(root.path()));
        CHECK(supply(root, "usb", {{"scope", "System"}}));
        CHECK(!linuxOnBattery(root.path()));
    }
    {
        QTemporaryDir root;
        CHECK(supply(root, "BAT0", {{"type", "Battery"}, {"status", "Full"}}));
        CHECK(!linuxOnBattery(root.path()));
    }
    return 0;
}
