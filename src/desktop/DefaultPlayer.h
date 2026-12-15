#pragma once

#include <QObject>
#include <QStringList>
#include <functional>
#include <optional>

class DefaultPlayer final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool offered READ offered NOTIFY changed)
    Q_PROPERTY(bool canChange READ canChange NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
public:
    enum class Kind { Video, Audio };
    using Completion = std::function<void(bool)>;
    struct System {
        Kind kind = Kind::Video;
        QStringList types;
        // Queries run off the UI thread. An unavailable query must never trigger an offer.
        std::function<std::optional<bool>(const QString &)> opens;
        // Only called on explicit user action. Complete on the UI thread.
        std::function<void(const QStringList &, Completion)> request;
    };
    static System platform(Kind kind);
    static System xdgSystem(Kind kind, const QString &program, const QString &desktopFile);
    explicit DefaultPlayer(System system);
    bool offered() const { return offer; }
    bool checking() const { return busy; }
    bool canChange() const { return !busy && !missing.isEmpty(); }
    QString status() const;
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void shown();
    Q_INVOKABLE void hidden();
    Q_INVOKABLE void dismiss(bool permanently);
    Q_INVOKABLE void makeDefault();
signals:
    void changed();
private:
    System system;
    QStringList missing;
    bool busy = false, checked = false, offer = false, seen = false, failed = false;
};
