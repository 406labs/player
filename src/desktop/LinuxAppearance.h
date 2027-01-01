#pragma once

#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QObject>
#include <QVariant>

class LinuxAppearance final : public QObject {
    Q_OBJECT
    // Undefined lets the QML binding keep following SystemPalette.
    Q_PROPERTY(QVariant dark READ dark NOTIFY darkChanged)
public:
    LinuxAppearance();
    QVariant dark() const;
    // Whether the desktop has answered, or there is none to ask.
    bool known() const { return answered; }
signals:
    void darkChanged();
private slots:
    void settingChanged(const QString &group, const QString &key, const QDBusVariant &value);
private:
    QDBusPendingReply<QDBusVariant> initial;
    QVariant changedScheme;
    bool answered = false;
};
