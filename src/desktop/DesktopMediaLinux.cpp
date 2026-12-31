#include "DesktopMedia.h"
#include "Playback.h"
#include <QCoreApplication>
#include <QGuiApplication>
#include <QDBusAbstractAdaptor>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QWindow>
#include <optional>

namespace {
constexpr auto path = "/org/mpris/MediaPlayer2";
constexpr auto playerInterface = "org.mpris.MediaPlayer2.Player";

class RootAdaptor final : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2")
    Q_PROPERTY(bool CanQuit READ yes CONSTANT)
    Q_PROPERTY(bool CanRaise READ yes CONSTANT)
    Q_PROPERTY(bool HasTrackList READ no CONSTANT)
    Q_PROPERTY(QString Identity READ identity CONSTANT)
    Q_PROPERTY(QString DesktopEntry READ desktopEntry CONSTANT)
    Q_PROPERTY(QStringList SupportedUriSchemes READ empty CONSTANT)
    Q_PROPERTY(QStringList SupportedMimeTypes READ empty CONSTANT)
    QWindow &window;
public:
    RootAdaptor(QObject *parent, QWindow &window) : QDBusAbstractAdaptor(parent), window(window) {}
    bool yes() const { return true; }
    bool no() const { return false; }
    QString identity() const { return QGuiApplication::applicationDisplayName(); }
    QString desktopEntry() const { return QGuiApplication::desktopFileName(); }
    QStringList empty() const { return {}; }
public slots:
    void Quit() { QMetaObject::invokeMethod(qApp, "quit", Qt::QueuedConnection); }
    void Raise() { bringForward(window); }
};

class PlayerAdaptor final : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2.Player")
    Q_PROPERTY(QString PlaybackStatus READ status)
    Q_PROPERTY(double Rate READ rate WRITE setRate)
    Q_PROPERTY(double MinimumRate READ minimumRate CONSTANT)
    Q_PROPERTY(double MaximumRate READ maximumRate CONSTANT)
    Q_PROPERTY(QVariantMap Metadata READ metadata)
    Q_PROPERTY(double Volume READ volume WRITE setVolume)
    Q_PROPERTY(qlonglong Position READ position)
    Q_PROPERTY(bool CanGoNext READ next)
    Q_PROPERTY(bool CanGoPrevious READ previous)
    Q_PROPERTY(bool CanPlay READ playable)
    Q_PROPERTY(bool CanPause READ playable)
    Q_PROPERTY(bool CanSeek READ canSeek)
    Q_PROPERTY(bool CanControl READ control CONSTANT)
    DesktopMedia &controller;
    DesktopMediaState state;
    quint64 session = 0;
    QDBusObjectPath track() const { return QDBusObjectPath(QString("/org/mpris/MediaPlayer2/track/%1").arg(session)); }

public:
    PlayerAdaptor(QObject *parent, DesktopMedia &controller) : QDBusAbstractAdaptor(parent), controller(controller) {}
    QString status() const { return !playable() ? "Stopped" : state.paused ? "Paused" : "Playing"; }
    double minimumRate() const { return Playback::minimumSpeed; }
    double maximumRate() const { return Playback::maximumSpeed; }
    double rate() const { return state.rate; }
    void setRate(double value) {
        if (value == 0) controller.command(MediaCommand::Pause);
        else controller.command(MediaCommand::Rate, value);
    }
    double volume() const { return state.volume / 100.; }
    void setVolume(double value) { controller.command(MediaCommand::Volume, value); }
    qlonglong position() const { return qRound64(controller.position() * 1e6); }
    bool next() const { return state.next; }
    bool previous() const { return state.previous; }
    // MPRIS gives PlayPause no effect on a player that can't pause, so this covers both.
    bool playable() const { return state.playable(); }
    bool canSeek() const { return state.accepts(MediaCommand::Seek); }
    bool control() const { return true; }
    QVariantMap metadata() const {
        if (!playable()) return {};
        return {{"mpris:trackid", QVariant::fromValue(track())},
                {"mpris:length", qRound64(state.duration * 1e6)}, {"xesam:title", state.title}};
    }
    void publish(const DesktopMediaState &s, bool seeked) {
        const bool changed = !s.sameMetadata(state);
        if (s.playable() && !s.sameTrack(state)) ++session;
        state = s;
        if (seeked) emit Seeked(position());
        if (!changed) return;
        auto message = QDBusMessage::createSignal(path, "org.freedesktop.DBus.Properties", "PropertiesChanged");
        const QVariantMap properties{{"PlaybackStatus", status()}, {"Metadata", metadata()}, {"Volume", volume()}, {"Rate", rate()},
            {"CanPlay", playable()}, {"CanPause", playable()}, {"CanGoNext", next()}, {"CanGoPrevious", previous()},
            {"CanSeek", canSeek()}};
        message << QString(playerInterface) << properties << QStringList{};
        QDBusConnection::sessionBus().send(message);
    }
signals:
    void Seeked(qlonglong position);
public slots:
    void Play() { controller.command(MediaCommand::Play); }
    void Pause() { controller.command(MediaCommand::Pause); }
    void PlayPause() { controller.command(MediaCommand::Toggle); }
    void Stop() { Pause(); }
    void Next() { controller.command(MediaCommand::Next); }
    void Previous() { controller.command(MediaCommand::Previous); }
    void Seek(qlonglong offset) { controller.command(MediaCommand::Skip, offset / 1e6); }
    void SetPosition(const QDBusObjectPath &id, qlonglong usec) {
        if (id == track() && usec >= 0 && usec <= state.duration * 1e6)
            controller.command(MediaCommand::Seek, usec / 1e6);
    }
};

class LinuxMedia final : public QObject, public DesktopMediaBackend {
    QDBusConnection bus = QDBusConnection::sessionBus();
    const QString service = QString("org.mpris.MediaPlayer2.Player.instance%1").arg(QCoreApplication::applicationPid());
    PlayerAdaptor *adaptor;
    bool appeared = false, registered = false;
    bool playingVideo = false;
    bool pending = false;
    bool gnome = false;
    std::optional<uint> cookie;

    QDBusMessage sleepCall(bool inhibit) const {
        const QString api = gnome ? "org.gnome.SessionManager" : "org.freedesktop.ScreenSaver";
        const QString object = gnome ? "/org/gnome/SessionManager" : "/org/freedesktop/ScreenSaver";
        return QDBusMessage::createMethodCall(api, object, api, inhibit ? "Inhibit" : "UnInhibit");
    }
    void release() {
        if (!cookie) return;
        auto message = sleepCall(false);
        message << *cookie;
        bus.call(message, QDBus::NoBlock);
        cookie.reset();
    }
    void inhibit() {
        if (pending || cookie) return;
        pending = true;
        auto call = sleepCall(true);
        call << QString("Player");
        if (gnome) call << uint(0);
        call << QString("Video playback");
        if (gnome) call << uint(8); // GNOME_SESSION_INHIBITOR_FLAG_IDLE
        auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(call), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *watcher) {
            QDBusPendingReply<uint> reply = *watcher;
            watcher->deleteLater();
            pending = false;
            if (reply.isError()) {
                if (playingVideo && !gnome) { gnome = true; inhibit(); }
                else if (playingVideo) qWarning("No display sleep inhibitor available");
                return;
            }
            cookie = reply.value();
            // Pause or unload can race with the asynchronous inhibit reply.
            if (!playingVideo) release();
        });
    }
public:
    LinuxMedia(DesktopMedia &controller, QWindow &window) {
        new RootAdaptor(this, window);
        adaptor = new PlayerAdaptor(this, controller);
    }
    // GNOME sends the keys to the player that appeared or played last. Showing History is neither.
    void appear() {
        appeared = true;
        registered = bus.registerObject(path, this, QDBusConnection::ExportAdaptors) && bus.registerService(service);
        if (!registered) qWarning("Could not register Player with MPRIS");
    }
    void publish(const DesktopMediaState &s, bool seeked) override {
        if (s.loaded && !appeared && bus.isConnected()) appear();
        if (registered) adaptor->publish(s, seeked);
        if (playingVideo == s.inhibitSleep() || !bus.isConnected()) return;
        playingVideo = s.inhibitSleep();
        if (playingVideo) inhibit(); else release();
    }
    ~LinuxMedia() override {
        release();
        if (registered) {
            bus.unregisterService(service);
            bus.unregisterObject(path);
        }
    }
};
}

std::unique_ptr<DesktopMediaBackend> DesktopMediaBackend::create(DesktopMedia &controller, QWindow &window) {
    return std::make_unique<LinuxMedia>(controller, window);
}

#include "DesktopMediaLinux.moc"
