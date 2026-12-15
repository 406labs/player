#include "LinuxAppearance.h"
#include <QDBusConnection>
#include <QGuiApplication>
#include <QPalette>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QtCore/qtestsupport_core.h>
#include <memory>

#define CHECK(test) do { if (!(test)) { qCritical() << __LINE__ << #test; return 1; } } while (false)

class Portal final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.portal.Settings")
public slots:
    QDBusVariant Read(const QString &group, const QString &key) {
        const uint initial = group == "org.freedesktop.appearance" && key == "color-scheme" ? 1 : 0;
        return QDBusVariant(QVariant::fromValue(QDBusVariant(initial)));
    }
signals:
    void SettingChanged(const QString &group, const QString &key, const QDBusVariant &value);
};

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    auto palette = app.palette();
    palette.setColor(QPalette::Window, Qt::white);
    app.setPalette(palette);
    Portal portal;
    // A same-connection Read completes before the event loop starts, so we
    // can check the initial binding separately from live D-Bus notifications.
    auto bus = QDBusConnection::sessionBus();
    CHECK(bus.registerObject("/org/freedesktop/portal/desktop", &portal,
                             QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
    CHECK(bus.registerService("org.freedesktop.portal.Desktop"));

    LinuxAppearance appearance;
    QQmlEngine engine;
    QQmlComponent stub(&engine);
    stub.setData(R"(import QtQuick
        QtObject {
            property var appearance: ({mode: 0, selected: 3})
            property var controller: ({})
            function themeIcon(background, accent) {}
        })", QUrl());
    std::unique_ptr<QObject> prefs(stub.create());
    CHECK(prefs);
    engine.rootContext()->setContextProperty("prefs", prefs.get());
    engine.rootContext()->setContextProperty("shell", prefs.get());
    engine.rootContext()->setContextProperty("linuxAppearance", &appearance);
    QQmlComponent component(&engine, QUrl("qrc:/InterfaceStyle.qml"));
    std::unique_ptr<QObject> style(component.create());
    CHECK(style);
    auto youtube = [&](bool dark) {
        return style->property("background").value<QColor>() == QColor(dark ? "#0f0f11" : "#f0f1f3")
            && style->property("accent").value<QColor>() == QColor(dark ? "#ff0000" : "#e00000");
    };
    auto change = [&](uint scheme, bool expectedDark) {
        emit portal.SettingChanged("org.freedesktop.appearance", "color-scheme", QDBusVariant(scheme));
        return QTest::qWaitFor([&] {
            return style->property("systemDark").toBool() == (scheme == 1) && youtube(expectedDark);
        }, 2000);
    };
    // GNOME starts dark, then switches to default and back with a light Qt palette.
    CHECK(youtube(true));
    CHECK(change(0, false));
    CHECK(change(1, true));
    prefs->setProperty("appearance", QVariantMap{{"mode", 1}, {"selected", 3}});
    CHECK(youtube(false) && change(2, false) && change(1, false));
    prefs->setProperty("appearance", QVariantMap{{"mode", 2}, {"selected", 3}});
    CHECK(youtube(true) && change(2, true));
    prefs->setProperty("appearance", QVariantMap{{"mode", 0}, {"selected", 3}});
    CHECK(youtube(false));

    // Explicit portal light overrides a dark Qt palette. No preference
    // resumes following that palette, including for a saved custom theme.
    palette.setColor(QPalette::Window, Qt::black);
    app.setPalette(palette);
    const QVariantMap theme{{"name", "Saved"}, {"light", "#eeeeee"}, {"lightAccent", "#112233"},
                            {"dark", "#121212"}, {"darkAccent", "#aabbcc"}};
    const QVariantMap saved{{"mode", 0}, {"selected", 3}, {"custom", QVariantList{theme}}};
    prefs->setProperty("appearance", saved);
    CHECK(style->property("background").value<QColor>() == QColor("#eeeeee"));
    emit portal.SettingChanged("org.freedesktop.appearance", "color-scheme", QDBusVariant(0u));
    CHECK(QTest::qWaitFor([&] {
        return style->property("background").value<QColor>() == QColor("#121212")
            && style->property("accent").value<QColor>() == QColor("#aabbcc");
    }, 2000));
    CHECK(prefs->property("appearance").toMap() == saved);
    return 0;
}

#include "LinuxAppearanceTests.moc"
