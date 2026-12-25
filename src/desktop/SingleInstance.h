#pragma once

#include <QObject>
#include <QString>
#include <functional>
#include <memory>

class QLocalServer;

// Keeps one Player window per user session. Later launches, such as Open with from
// the desktop shell, hand their file to the running window and exit.
class SingleInstance final : public QObject {
public:
    // The name identifies the session; tests pass their own.
    explicit SingleInstance(QString name);
    ~SingleInstance() override;
    static QString userName(bool dev);

    // Returns true when another Player accepted the file (an empty path only raises
    // its window). Returns false when this process should start Player itself.
    // The activation token is this launch's Wayland XDG_ACTIVATION_TOKEN, which lets
    // the running Player take focus.
    // A cold start can take several seconds, so wait for the running Player to listen.
    bool forward(const QString &media, const QString &activation = {}, int waitMs = 15000);
    // True after forward() when this process owns the session lock.
    bool owner() const { return primary; }
    // Accepts files from later launches. Only the process that owns the session lock listens.
    bool listen(std::function<void(const QString &media, const QString &activation)> open);

private:
    bool claim();
    QString name;
    bool primary = false;
#ifdef Q_OS_WIN
    void *mutex = nullptr;
#else
    int lockFile = -1;
#endif
    QLocalServer *server = nullptr;
};
