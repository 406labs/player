#pragma once

#include <QObject>
#include <QPointer>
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
        // The request only opens the system's settings, where every kind is chosen.
        bool opensSettings = false;
    };
    static System platform(Kind kind);
    static System xdgSystem(Kind kind, const QString &program, const QString &desktopFile);
    explicit DefaultPlayer(System system);
    bool offered() const { return offer; }
    bool checking() const { return busy; }
    bool known() const { return checked; }
    bool opensSettings() const { return system.opensSettings; }
    // Neither "Don't ask again" nor a recent offer stands in the way.
    static bool mayOffer();
    static void snooze();
    static void neverOffer();
    bool canChange() const { return !busy && !missing.isEmpty(); }
    QString status() const;
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void shown();
    Q_INVOKABLE void hidden();
    Q_INVOKABLE void dismiss(bool permanently);
    Q_INVOKABLE void makeDefault();
    void makeDefault(Completion done);
    // The offer was answered elsewhere.
    void withdraw();
signals:
    void changed();
    // The offer was seen and left, or answered.
    void answered();
private:
    System system;
    QStringList missing;
    bool busy = false, checked = false, offer = false, seen = false, failed = false;
};

// The empty History offers video and audio in one question. An answer here counts for
// the video offer above the cards, and the other way around.
class DefaultOffer final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool offered READ offered NOTIFY changed)
    Q_PROPERTY(bool video READ video NOTIFY changed)
    Q_PROPERTY(bool audio READ audio NOTIFY changed)
    Q_PROPERTY(bool canChange READ canChange NOTIFY changed)
public:
    DefaultOffer(DefaultPlayer &video, DefaultPlayer &audio);
    bool offered() const { return open && (wantsVideo || wantsAudio); }
    bool video() const { return wantsVideo; }
    bool audio() const { return wantsAudio; }
    bool canChange() const;
    // The empty History is on screen. Audio is only queried from here.
    Q_INVOKABLE void prepare();
    Q_INVOKABLE void shown();
    Q_INVOKABLE void hidden();
    Q_INVOKABLE void dismiss(bool permanently);
    Q_INVOKABLE void makeDefault();
signals:
    void changed();
private:
    void update();
    void close();
    DefaultPlayer &videos, &audios;
    bool open, prepared = false, decided = false, seen = false, wantsVideo = false, wantsAudio = false;
};
