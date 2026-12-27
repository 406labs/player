#pragma once
#include <QCoreApplication>
#include <QEvent>
#include <QSettings>
#include <QTimer>

// Settings that change at every step of a drag or a held key. The rest of Player reads a new value
// at once, but the file waits until the changes pause, because saving it can hold up the window.
// Quitting saves a change that still waits.
// Creating another QSettings saves them early, so code that runs at every step must use this one.
class DelayedSettings : public QSettings {
public:
    DelayedSettings() {
        delay.setSingleShot(true);
        delay.setInterval(500);
        connect(&delay, &QTimer::timeout, this, &QSettings::sync);
        connect(qApp, &QCoreApplication::aboutToQuit, this, &QSettings::sync);
    }
    void setValue(const QString &key, const QVariant &value) {
        QSettings::setValue(key, value);
        delay.start();
    }

protected:
    // Qt asks for a save as soon as the event loop runs again.
    bool event(QEvent *event) override {
        if (event->type() != QEvent::UpdateRequest) return QSettings::event(event);
        if (!delay.isActive()) delay.start();
        return true;
    }

private:
    QTimer delay;
};
