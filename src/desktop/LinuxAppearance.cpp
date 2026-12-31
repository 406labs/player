#include "LinuxAppearance.h"
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>

namespace {
constexpr auto service = "org.freedesktop.portal.Desktop";
constexpr auto path = "/org/freedesktop/portal/desktop";
constexpr auto settings = "org.freedesktop.portal.Settings";
constexpr auto appearance = "org.freedesktop.appearance";
constexpr auto colorScheme = "color-scheme";
}

LinuxAppearance::LinuxAppearance() {
    auto bus = QDBusConnection::sessionBus();
    answered = !bus.isConnected();
    if (answered) return;
    bus.connect(service, path, settings, "SettingChanged", this,
                SLOT(settingChanged(QString,QString,QDBusVariant)));

    auto request = QDBusMessage::createMethodCall(service, path, settings, "Read");
    request << QString(appearance) << QString(colorScheme);
    initial = bus.asyncCall(request);
    auto *read = new QDBusPendingCallWatcher(initial, this);
    connect(read, &QDBusPendingCallWatcher::finished, read, &QObject::deleteLater);
    connect(read, &QDBusPendingCallWatcher::finished, this, [this] {
        answered = true;
        emit darkChanged();
    });
}

void LinuxAppearance::settingChanged(const QString &group, const QString &key, const QDBusVariant &value) {
    if (group != appearance || key != colorScheme) return;
    changedScheme = value.variant();
    emit darkChanged();
}

QVariant LinuxAppearance::dark() const {
    // Use an already completed reply on the first QML frame, before the event
    // loop delivers finished(). A newer SettingChanged always takes priority.
    auto value = changedScheme;
    if (!value.isValid() && initial.isFinished() && initial.isValid()) {
        // Read supports older portals and wraps the setting in an extra variant.
        value = initial.value().variant();
        if (value.metaType() == QMetaType::fromType<QDBusVariant>())
            value = value.value<QDBusVariant>().variant();
    }
    // XDG appearance: 1 prefers dark, 2 prefers light, 0 has no preference.
    const auto scheme = value.toUInt();
    return scheme == 1 || scheme == 2 ? QVariant(scheme == 1) : QVariant();
}
