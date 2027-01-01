#include "AppIcon.h"
#include "Profile.h"
#include "Quitting.h"
#include "Playback.h"
#include "AudioVisualizer.h"
#include "DesktopMedia.h"
#include "DefaultPlayer.h"
#include "LinuxIntegration.h"
#include "DesktopMenus.h"
#include "JobFolder.h"
#include "History.h"
#include "Navigation.h"
#include "Preferences.h"
#include "FinderTracking.h"
#include "OnlineSubtitles.h"
#include "OpenSubtitles.h"
#include "LanguageDownload.h"
#include "LineSearch.h"
#include "LocalTranscription.h"
#include "MediaExtraction.h"
#include "MediaTypes.h"
#include "SubtitleBatch.h"
#include "WhisperProtocol.h"
#include "TVmaze.h"
#include "Segments.h"
#include "ClipExport.h"
#include "AudioWaveform.h"
#include "SubtitleSync.h"
#include "Smoke.h"
#include "SmokeHelpers.h"
#include "VideoSurface.h"
#include "UiWatchdog.h"
#include "Updates.h"
#include "ReleaseNotes.h"
#include "WindowsIntegration.h"
#include "QuitKey.h"
#include "SingleInstance.h"
#include "Startup.h"
#include "WindowPlacement.h"
#ifdef Q_OS_MACOS
#include "macos/AppNap.h"
#include "macos/Dock.h"
#endif
#ifdef Q_OS_LINUX
#include "LinuxAppearance.h"
#include "linux/AudioPreviews.h"
#endif
#include <QMessageBox>
#include <QPushButton>
#if defined(Q_OS_MACOS) || defined(Q_OS_LINUX)
#include "SwiftPreferences.h"
#endif
#include <QAccessible>
#include <QApplication>
#include <QKeyEvent>
#include <QSinglePointEvent>
#include <QColorDialog>
#include <QFileDialog>
#include <QIcon>
#include <QCommandLineParser>
#include <QFileInfo>
#include <QDir>
#include <QFile>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickGraphicsDevice>
#include <QQuickRenderControl>
#include <QQuickWindow>
#include <QScreen>
#include <QScopeGuard>
#include <QSettings>
#include <QTemporaryDir>
#include <QSet>
#include <QTimer>
#include <QStandardPaths>
#include <clocale>
#include <cstdio>
#include <thread>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

class Shell : public QObject, QAccessible::ActivationObserver {
    Q_OBJECT
    enum class Mode { Normal, Pip, MiniPlayer };
    Mode mode = Mode::Normal;
    Q_PROPERTY(bool compact READ compact NOTIFY modeChanged)
    Q_PROPERTY(bool miniPlayer READ miniPlayer NOTIFY modeChanged)
    Q_PROPERTY(bool fullscreen READ fullscreen NOTIFY fullscreenChanged)
    Q_PROPERTY(bool shiftHeld READ shiftHeld NOTIFY shiftHeldChanged)
    // A screen reader, or anything else that reads the window through the accessibility system.
    Q_PROPERTY(bool screenReader READ screenReader NOTIFY screenReaderChanged)
    // Player.qml decides when the pointer rests over the picture. An override cursor
    // applies at once, also while the pointer stays still, unlike an item's cursorShape.
    Q_PROPERTY(bool pointerHidden READ pointerHidden WRITE setPointerHidden NOTIFY pointerHiddenChanged)
signals:
    void modeChanged();
    void pointerActivity(bool inside);
    void fullscreenChanged();
    void shiftHeldChanged();
    void screenReaderChanged();
    void pointerHiddenChanged();
public:
    ~Shell() override { QAccessible::removeActivationObserver(this); }
    Shell(QQuickWindow &window, Playback &player, bool hidden) : window(window), player(player), hidden(hidden) {
        if (!hidden) {
            initialPosition = WindowPlacement::restore(window, wayland);
            // Read the final geometry after Qt delivers this batch of move,
            // resize and state changes, before the user's next action.
            placementTimer.setSingleShot(true);
            connect(&placementTimer, &QTimer::timeout, this, [this] {
                if (this->window.isVisible()) rememberWindow();
            });
        }
        QAccessible::installActivationObserver(this);
        window.installEventFilter(this);
        connect(&window, &QWindow::windowStateChanged, this, &Shell::fullscreenChanged);
        connect(&player, &Playback::restoreWindow, this, [this] {
            // Leaving PiP or the Mini player can return to full screen.
            if (compact()) toggleCompact();
#ifndef Q_OS_MACOS
            // Off macOS a full-screen window has no title bar, so History would have
            // no visible way to close or leave it. macOS shows its bar at the top.
            if (this->window.windowState() == Qt::WindowFullScreen) toggleFullscreen();
#endif
        });
        connect(&player, &Playback::mediaReady, this, [this] {
            // Track lists are empty between files. Decide once the new file is ready.
            if (!compact()) return;
            if (mode != mediaMode()) restore();
            else if (mode == Mode::Pip) fitPip(this->window.screen(), this->window.width());
        });
        connect(&player, &Playback::videoAspectChanged, this, [this] {
            if (mode == Mode::Pip) fitPip(this->window.screen(), this->window.width());
        });
        connect(qApp, &QCoreApplication::aboutToQuit, this, [this] {
            setPointerHidden(false);
            if (compact()) saveFloatingPosition();
            if (!this->hidden) {
                if (this->window.isVisible()) rememberWindow();
                placement.save(wayland);
            }
        });
    }
    void showWindow() {
        window.show();
        // Some platforms apply the frame margins only when mapping the window.
        if (initialPosition && window.framePosition() != *initialPosition)
            window.setFramePosition(*initialPosition);
    }
    bool compact() const { return mode != Mode::Normal; }
    bool miniPlayer() const { return mode == Mode::MiniPlayer; }
    bool fullscreen() const { return window.windowState() == Qt::WindowFullScreen; }
    bool shiftHeld() const { return shiftDown; }
    bool screenReader() const { return QAccessible::isActive(); }
    void accessibilityActiveChanged(bool) override { emit screenReaderChanged(); }
    bool pointerHidden() const { return pointerBlank; }
    void setPointerHidden(bool hide) {
        if (hide == pointerBlank) return;
        pointerBlank = hide;
        if (hide) QGuiApplication::setOverrideCursor(Qt::BlankCursor);
        else QGuiApplication::restoreOverrideCursor();
        emit pointerHiddenChanged();
    }
    Q_INVOKABLE QUrl chooseLocalModel(const QString &model, const QString &suffix) {
        if (hidden) return {};
        const auto filter = tr("%1 files (*.%2)").arg(suffix.toUpper(), suffix);
        return QUrl::fromLocalFile(QFileDialog::getOpenFileName(nullptr, tr("Choose a file for %1").arg(model), {}, filter));
    }
    Q_INVOKABLE QStringList chooseVideos() {
        if (hidden) return {};
        QStringList types;
        for (const auto &suffix : mediaSuffixes()) if (!audioSuffixes().contains(suffix)) types << "*." + suffix;
        return QFileDialog::getOpenFileNames(nullptr, tr("Choose videos"), {}, tr("Videos (%1)").arg(types.join(' ')));
    }
    Q_INVOKABLE QUrl chooseSubtitleFolder() {
        if (hidden) return {};
        return QUrl::fromLocalFile(QFileDialog::getExistingDirectory(nullptr, tr("Save subtitles in folder")));
    }
    Q_INVOKABLE QString pickColor(QColor initial) {
        if (hidden) return {};
        const auto color = QColorDialog::getColor(initial, nullptr, tr("Theme color"));
        return color.isValid() ? color.name() : QString();
    }
    Q_INVOKABLE void themeIcon(QColor background, QColor accent) {
        if (!background.isValid() || !accent.isValid()) return;
        if (background == iconBackground && accent == iconAccent) return;
        // A build made from source keeps its badge in every theme, here and in Finder.
        const auto icon = AppIcon::themed(background, accent);
        // The smoke test reads this icon back. Its process has no window, taskbar or Dock entry.
        QApplication::setWindowIcon(QIcon(QPixmap::fromImage(icon)));
#ifdef Q_OS_MACOS
        const bool monoDark = background == QColor(Qt::black) && accent == QColor(Qt::white);
        // Leave a user's own Finder override alone on an ordinary Mono launch, and always in a test.
        if (!hidden && (!monoDark || iconBackground.isValid()))
            AppIcon::persist(monoDark ? QImage() : icon);
#endif
        iconBackground = background;
        iconAccent = accent;
    }
    Q_INVOKABLE bool startDrag(int edges, QPoint global) {
        dragEdges = Qt::Edges::fromInt(edges);
        dragStart = global;
        dragRect = window.geometry();
        // Compositors own Wayland placement. Elsewhere use our own edge handling
        // to keep a fixed video aspect and the opposite edge anchored.
        if (hidden || !wayland) return false;
        return dragEdges ? window.startSystemResize(dragEdges) : window.startSystemMove();
    }
    Q_INVOKABLE void dragTo(QPoint global) {
        // Fallback for platforms without a native move or resize operation.
        const QPoint delta = global - dragStart;
        QRect rect = dragRect;
        if (!dragEdges) {
            // Always use the unsnapped drag origin. The pointer can pull the
            // window through the magnetic zone in either direction.
            rect.translate(delta);
            const QPoint target = snappedPosition(rect);
            if (target != window.position()) window.setPosition(target);
            return;
        }
        if (dragEdges & Qt::LeftEdge)
            rect.setLeft(qMin(rect.left() + delta.x(), rect.right() - window.minimumWidth() + 1));
        if (dragEdges & Qt::RightEdge)
            rect.setWidth(qMax(window.minimumWidth(), rect.width() + delta.x()));
        if (dragEdges & Qt::TopEdge)
            rect.setTop(qMin(rect.top() + delta.y(), rect.bottom() - window.minimumHeight() + 1));
        if (dragEdges & Qt::BottomEdge)
            rect.setHeight(qMax(window.minimumHeight(), rect.height() + delta.y()));
        const bool vertical = dragEdges & (Qt::TopEdge | Qt::BottomEdge);
        const bool horizontal = dragEdges & (Qt::LeftEdge | Qt::RightEdge);
        const bool byHeight = vertical && (!horizontal || qAbs(delta.y()) * ratio > qAbs(delta.x()));
        rect.setSize(pipSize(byHeight ? qRound(rect.height() * ratio) : rect.width()));
        if (dragEdges & Qt::LeftEdge) rect.moveRight(dragRect.right());
        if (dragEdges & Qt::TopEdge) rect.moveBottom(dragRect.bottom());
        window.setGeometry(rect);
    }
    Q_INVOKABLE void toggleCompact() {
        // Changing the flags of a visible window drops its keyboard focus on macOS, and
        // show() doesn't bring it back, so the shortcut couldn't switch back.
        const bool active = window.isActive();
        if (!compact()) {
            const auto target = mediaMode();
            if (!player.loaded || target == Mode::Normal) return;
            rememberWindow();
            mode = target;
            previousState = window.windowState();
            if (previousState != Qt::WindowNoState) window.setWindowState(Qt::WindowNoState);
            previous = window.geometry();
            previousFlags = window.flags();
            window.setFlags(previousFlags | Qt::WindowStaysOnTopHint | Qt::FramelessWindowHint);
            QSettings settings;
            settings.beginGroup(positionGroup());
            auto *screen = window.screen();
            const auto name = settings.value("screen").toString();
            for (auto *candidate : QGuiApplication::screens())
                if (!name.isEmpty() && candidate->name() == name) screen = candidate;
            if (miniPlayer()) {
                const QSize size(360, 112);
                window.setMinimumSize(size);
                window.setMaximumSize(size);
                window.resize(size);
            } else {
                fitPip(screen, settings.value("width", 400).toInt());
            }
            if (!wayland && screen) {
                const auto area = screen->availableGeometry();
                const int dx = area.width() - window.width(), dy = area.height() - window.height();
                const auto x = settings.value("x", 1.).toDouble(), y = settings.value("y", 0.).toDouble();
                window.setPosition(area.topLeft() + QPoint(qRound(dx * qBound(0., x, 1.)),
                                                           qRound(dy * qBound(0., y, 1.))));
            }
        } else {
            saveFloatingPosition();
            window.setMaximumSize({16777215, 16777215});
            window.setMinimumSize({320, 200});
            window.setFlags(previousFlags);
            window.setGeometry(previous);
            mode = Mode::Normal;
        }
        emit modeChanged();
        if (!compact() && previousState != Qt::WindowNoState) window.setWindowState(previousState);
        if (!hidden) window.show();
        if (active && !hidden) window.requestActivate();
    }
    Q_INVOKABLE void toggleFullscreen() {
        if (compact()) toggleCompact();
        rememberWindow();
        window.setWindowState(window.windowState() == Qt::WindowFullScreen ? Qt::WindowNoState : Qt::WindowFullScreen);
    }
    Q_INVOKABLE void restore() {
        if (compact()) toggleCompact();
        else if (window.windowState() == Qt::WindowFullScreen) toggleFullscreen();
    }
    // A wheel step over the picture changes volume or speed. Revealing the controls
    // then could slide them under the pointer mid-scroll.
    Q_INVOKABLE void wheelUsedForPlayback() { playbackWheels.insert(wheelSequence); }
private:
    // Several wheel events can be delivered before the first decision runs, so each one is numbered.
    quint64 wheelSequence = 0;
    QSet<quint64> playbackWheels;
    bool insideWindow(QPointF pos) const {
        return pos.x() >= 0 && pos.x() < window.width() && pos.y() >= 0 && pos.y() < window.height();
    }
    void rememberWindow() {
        if (!hidden) placement.remember(window, compact());
    }
    Mode mediaMode() const {
        if (player.hasVideo) return Mode::Pip;
        return player.audioOnly() ? Mode::MiniPlayer : Mode::Normal;
    }
    QColor iconBackground, iconAccent;
    bool shiftDown = false;
    void setShiftHeld(bool held) {
        if (shiftDown == held) return;
        shiftDown = held;
        emit shiftHeldChanged();
    }
    // Watch the window before controls or PiP drag handles consume the event.
    // Quick can resend hover events on a repaint under a stationary cursor.
    bool eventFilter(QObject *object, QEvent *event) override {
        switch (event->type()) {
        case QEvent::Show:
        case QEvent::Close:
            rememberWindow();
            break;
        case QEvent::Move:
        case QEvent::Resize:
            if (!hidden && !compact() && !placementTimer.isActive()) placementTimer.start();
            break;
        case QEvent::KeyPress:
        case QEvent::KeyRelease: {
            const auto *key = static_cast<QKeyEvent *>(event);
            if (key->key() == Qt::Key_Shift && !key->isAutoRepeat())
                setShiftHeld(event->type() == QEvent::KeyPress);
            break;
        }
        case QEvent::FocusOut:
            setShiftHeld(false);
            break;
        case QEvent::FocusIn:
        case QEvent::Enter:
            if (!hidden) setShiftHeld(QGuiApplication::queryKeyboardModifiers().testFlag(Qt::ShiftModifier));
            if (event->type() == QEvent::Enter) emit pointerActivity(true);
            break;
        case QEvent::Leave:
            emit pointerActivity(false);
            break;
        case QEvent::Hide:
            setPointerHidden(false);
            break;
        case QEvent::MouseMove:
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonDblClick:
        case QEvent::MouseButtonRelease: {
            // PiP can receive a click while another window has keyboard focus.
            const auto *pointer = static_cast<QSinglePointEvent *>(event);
            setShiftHeld(pointer->modifiers().testFlag(Qt::ShiftModifier));
            // A grabbed slider still receives moves and releases outside the window.
            emit pointerActivity(insideWindow(pointer->position()));
            break;
        }
        case QEvent::Wheel: {
            const auto *wheel = static_cast<QWheelEvent *>(event);
            setShiftHeld(wheel->modifiers().testFlag(Qt::ShiftModifier));
            const bool inside = insideWindow(wheel->position());
            // This filter runs before the scene delivers the event, so decide once it has.
            const quint64 sequence = ++wheelSequence;
            QMetaObject::invokeMethod(this, [this, inside, sequence] {
                if (!playbackWheels.remove(sequence)) emit pointerActivity(inside);
            }, Qt::QueuedConnection);
            break;
        }
        default: break;
        }
        return QObject::eventFilter(object, event);
    }
    QPoint snappedPosition(const QRect &frame) const {
        if (wayland) return frame.topLeft();
        auto *screen = QGuiApplication::screenAt(frame.center());
        if (!screen) screen = window.screen();
        if (!screen) return frame.topLeft();
        const auto area = screen->availableGeometry();
        const auto snap = [](int position, int first, int last) {
            constexpr int threshold = 20;
            const int nearest = qAbs(position - first) < qAbs(position - last) ? first : last;
            return qAbs(position - nearest) <= threshold ? nearest : position;
        };
        return {snap(frame.x(), area.x(), area.x() + area.width() - frame.width()),
                snap(frame.y(), area.y(), area.y() + area.height() - frame.height())};
    }
    QSize pipSize(int width) const {
        const int w = qBound(window.minimumWidth(), width, window.maximumWidth());
        return {w, qRound(w / ratio)};
    }
    void fitPip(QScreen *screen, int width) {
        ratio = player.videoAspect > 0 ? qBound(.25, player.videoAspect, 4.) : 16. / 9.;
        const auto area = screen ? screen->availableSize() : QSize(1280, 800);
        const int maximum = qRound(qMin(qMin(900., area.width() * .8), qMin(600., area.height() * .8) * ratio));
        const int minimum = qMin(maximum, qMax(240, qRound(156 * ratio)));
        window.setMinimumSize({minimum, qRound(minimum / ratio)});
        window.setMaximumSize({maximum, qRound(maximum / ratio)});
        window.resize(pipSize(width));
        // A taller ratio can push a bottom-corner PiP below the screen.
        if (!wayland && screen) {
            const auto bounds = screen->availableGeometry();
            window.setPosition(qBound(bounds.x(), window.x(), bounds.right() + 1 - window.width()),
                               qBound(bounds.y(), window.y(), bounds.bottom() + 1 - window.height()));
        }
    }
    QString positionGroup() const { return miniPlayer() ? "miniPlayer" : "pip"; }
    void saveFloatingPosition() {
        QSettings settings;
        settings.beginGroup(positionGroup());
        if (!miniPlayer()) settings.setValue("width", window.width());
        if (wayland || !window.screen()) return;
        const auto area = window.screen()->availableGeometry();
        settings.setValue("screen", window.screen()->name());
        settings.setValue("x", double(window.x() - area.x()) / qMax(1, area.width() - window.width()));
        settings.setValue("y", double(window.y() - area.y()) / qMax(1, area.height() - window.height()));
    }
    const bool wayland = QGuiApplication::platformName().startsWith("wayland");
    WindowPlacement placement;
    std::optional<QPoint> initialPosition;
    QTimer placementTimer;
    double ratio = 16. / 9.;
    Qt::WindowFlags previousFlags;
    QQuickWindow &window;
    Playback &player;
    bool hidden;
    bool pointerBlank = false;
    Qt::WindowState previousState = Qt::WindowNoState;
    Qt::Edges dragEdges;
    QPoint dragStart;
    QRect previous, dragRect;
};

int main(int argc, char **argv) {
    // Keep the smoke process out of the Dock, including during QApplication startup. Without
    // this Qt would turn it into a normal app.
    const auto arguments = QList<QByteArray>(argv + 1, argv + argc);
    if (arguments.contains("--headless")) qputenv("QT_MAC_DISABLE_FOREGROUND_APPLICATION_TRANSFORM", "1");
#ifdef Q_OS_MACOS
    hideHeadlessRun(arguments);
    // About half a minute after launch, App Nap would stretch every short wait to about 100 ms,
    // in mpv too. The window you watch in isn't slowed like that, so neither are the checks.
    if (arguments.contains("--headless")) preventAppNap();
#endif
#ifdef Q_OS_WIN
    // player.exe is a GUI program, so Qt would send log messages to the debugger.
    // Headless runs report their checks through the log, so keep it on stderr.
    if (arguments.contains("--headless")) qputenv("QT_FORCE_STDERR_LOGGING", "1");
#endif
#ifdef Q_OS_WIN
    // Isolate the GUI thread before Qt creates any HWNDs. The private desktop
    // stays inactive and Windows releases it when the smoke process exits.
    const bool privateDesktop = arguments.contains("--headless") && arguments.contains("--settings");
    if (privateDesktop) {
        const auto name = QStringLiteral("PlayerSmoke-%1").arg(GetCurrentProcessId());
        auto desktop = CreateDesktopW(reinterpret_cast<LPCWSTR>(name.utf16()), nullptr, nullptr,
                                      0, GENERIC_ALL, nullptr);
        if (!desktop || !SetThreadDesktop(desktop)) {
            qCritical("Cannot isolate test desktop: %lu", GetLastError());
            return 2;
        }
    }
#endif
    QSurfaceFormat format;
#ifdef Q_OS_MACOS
    format.setVersion(4, 1);
    format.setProfile(QSurfaceFormat::CoreProfile);
#endif
    format.setDepthBufferSize(24);
    format.setStencilBufferSize(8);
    QSurfaceFormat::setDefaultFormat(format);
    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
#ifdef Q_OS_LINUX
    // The AppImage has no desktop theme plugin, so ask the desktop portal for file dialogs.
    // Qt keeps its own dialog when there is no portal.
    const bool portal = qEnvironmentVariableIsSet("APPIMAGE") && !arguments.contains("--headless") && !qEnvironmentVariableIsSet("QT_QPA_PLATFORMTHEME");
    if (portal) qputenv("QT_QPA_PLATFORMTHEME", "xdgdesktopportal");
#endif
    PlayerApplication app(argc, argv);
#ifdef Q_OS_LINUX
    // Programs that Player opens choose their own theme.
    if (portal) qunsetenv("QT_QPA_PLATFORMTHEME");
    // Use the AppImage's FFmpeg tools ahead of any on the system.
    if (!appImageFile(QCoreApplication::applicationDirPath()).isEmpty())
        qputenv("PATH", QFile::encodeName(QCoreApplication::applicationDirPath()) + ":" + qgetenv("PATH"));
#endif
#ifdef Q_OS_MACOS
    // A staged bundle must also work on a Mac without Homebrew.
    const auto helpers = QCoreApplication::applicationDirPath() + "/../Helpers";
    if (QFileInfo(helpers + "/ffmpeg").isExecutable() && QFileInfo(helpers + "/ffprobe").isExecutable())
        qputenv("PATH", QFile::encodeName(QDir::cleanPath(helpers)) + ":" + qgetenv("PATH"));
    else // Finder launches unbundled development builds with a minimal PATH.
        qputenv("PATH", qgetenv("PATH") + ":/opt/homebrew/bin:/usr/local/bin");
#endif
    std::setlocale(LC_NUMERIC, "C");
    // A build made from source names itself apart from the installed Player, and keeps its
    // own settings, history and caches.
    const bool dev = AppIcon::devBuild();
    Profile::apply(dev ? Profile::dev() : Profile::release());
    app.setApplicationDisplayName(dev ? "Player Dev" : "Player");
#ifdef Q_OS_LINUX
    app.setDesktopFileName(LinuxIntegration::desktopId());
#endif
    app.setApplicationVersion(Updates::version());
    QCommandLineParser args;
    // Installed AppImages run the update they downloaded with --version and replace themselves
    // only when it prints "PlayerQt X.Y.Z", so this keeps the prototype's name.
    const QCommandLineOption version({"v", "version"}, "Displays version information.");
    args.addOption(version);
    args.addHelpOption();
    args.addOption({"headless", "Run the graphics smoke test with an offscreen scene."});
#if defined(Q_OS_MACOS) || defined(Q_OS_LINUX)
    args.addOption({"check-migration", "Rehearse migration from a copied Swift profile into temporary storage.", "directory"});
    args.addOption({"import-profile", "Import a copied Swift profile into Player and exit.", "directory"});
    args.addOption({"import-installed-profile", "Import the installed Player profile and exit."});
    args.addOption({"rollback-profile", "Undo the last profile import and exit."});
#endif
    args.addOption({"soak", "Repeat the headless playback stress test for at least this many seconds.", "seconds"});
    args.addOption({"benchmark", "Measure event-driven headless playback after a four-second warmup.", "seconds"});
    args.addOption({"settings", "Open Settings at launch."});
#ifdef Q_OS_MACOS
    args.addOption({"continue-last", "Continue the last video, like the Play/Pause key when it opens Player."});
#endif
    if (dev) args.addOption({"copy-release-profile", "Replace Player Dev's settings and history with a copy of Player's."});
    args.addOption({"capture", "Save a smoke-test frame to this path.", "png"});
    args.addPositionalArgument("media", "Local media file.", "[media]");
    args.process(app);
    if (args.isSet(version)) {
        std::fputs(qPrintable("PlayerQt " + app.applicationVersion() + "\n"), stdout);
        return 0;
    }
    const bool smoke = args.isSet("headless");
    const int soakSeconds = args.value("soak").toInt();
    const int benchmark = args.value("benchmark").toInt();
    if (args.isSet("benchmark") && (!smoke || args.isSet("settings") || args.isSet("soak")
                                   || benchmark < 1 || benchmark > 3600)) {
        qCritical("Use --headless --benchmark <1-3600 seconds> with a local media file");
        return 2;
    }
    if (args.isSet("soak") && (!smoke || args.isSet("settings") || soakSeconds < 1)) {
        qCritical("Use --headless --soak <positive seconds> with the smoke.sh fixtures");
        return 2;
    }
#ifdef Q_OS_WIN
    const bool presentationTest = smoke && args.isSet("settings") && privateDesktop;
#else
    const bool presentationTest = smoke && args.isSet("settings")
        && app.platformName().startsWith("wayland") && qgetenv("WAYLAND_DISPLAY") == "player-qt-smoke";
#endif
    const bool offscreen = smoke && !presentationTest;
    const QString media = args.positionalArguments().value(0);
    // Player moves the profile earlier builds kept under the Qt prototype's names. Player Dev
    // starts from a copy of Player's, or of that older profile while Player hasn't moved it.
    // Returns false when Player should quit.
    const auto prepareProfile = [&] {
        if (dev) {
            const bool again = args.isSet("copy-release-profile");
            if ((again || Profile::wantsCopy(Profile::dev())) && !Profile::copy(Profile::source(), Profile::dev()))
                qWarning("Couldn't copy all of Player's profile into Player Dev.");
            return true;
        }
        for (;;) {
            switch (Profile::move(Profile::legacy(), Profile::release())) {
            case Profile::Moved::Done: return true;
            case Profile::Moved::Pending:
                qWarning("Some of the previous profile couldn't move. Player tries again on the next launch.");
                return true;
            case Profile::Moved::Failed: break;
            }
            // Nothing may write the new profile before the move, or the next launch couldn't tell.
            QMessageBox box(QMessageBox::Warning, QObject::tr("Player"),
                QObject::tr("Player couldn’t move your settings and history"));
            box.setInformativeText(QObject::tr("This version keeps them in a new place. Quit other copies of Player, "
                "make sure your disk has free space and try again. If you start without them, they stay where "
                "they are and Player starts with default settings."));
            auto *retry = box.addButton(QObject::tr("Try Again"), QMessageBox::AcceptRole);
            auto *fresh = box.addButton(QObject::tr("Start Without Them"), QMessageBox::DestructiveRole);
            box.addButton(QObject::tr("Quit"), QMessageBox::RejectRole);
            box.setDefaultButton(retry);
            box.exec();
            if (box.clickedButton() == retry) continue;
            return box.clickedButton() == fresh && Profile::settle(Profile::release());
        }
    };
#if defined(Q_OS_MACOS) || defined(Q_OS_LINUX)
    const bool importing = args.isSet("import-profile");
    const bool rollback = args.isSet("rollback-profile");
    const bool installed = args.isSet("import-installed-profile");
    if (importing || rollback || installed) {
        if (int(importing) + int(rollback) + int(installed) != 1 || (importing && args.value("import-profile").trimmed().isEmpty())
            || smoke || args.isSet("settings") || args.isSet("check-migration") || !args.positionalArguments().isEmpty()) {
            qCritical("Run one profile operation on its own with Player closed.");
            return 2;
        }
        // The import and its journal belong in this version's profile.
        if (!prepareProfile()) return 1;
        if (installed) return importInstalledProfile(LegacyProfile::installed());
        return migrateProfile(args.value("import-profile"), rollback);
    }
#endif
    // Each edition hands files to its own window. Headless runs stay independent.
    std::unique_ptr<SingleInstance> instance;
    if (!smoke) {
        instance = std::make_unique<SingleInstance>(SingleInstance::userName(dev));
        if (instance->forward(media, qEnvironmentVariable("XDG_ACTIVATION_TOKEN"))) {
            if (!dev || !args.isSet("copy-release-profile")) return 0;
            qCritical("Quit Player Dev before copying Player's profile.");
            return 2;
        }
        instance->listen([&app](const QString &path, const QString &activation) {
            app.open(path.isEmpty() ? QUrl() : QUrl::fromLocalFile(path), activation);
        });
    }
    QTemporaryDir settings;
    if (smoke) {
        QStandardPaths::setTestModeEnabled(true);
        qunsetenv("PLAYER_QT_IMPORT_HISTORY");
        qunsetenv("PLAYER_QT_IMPORT_PLAYBACK");
        if (!settings.isValid()) { qCritical("Cannot create temporary profile"); return 2; }
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
#if defined(Q_OS_MACOS) || defined(Q_OS_LINUX)
        if (args.isSet("check-migration")) {
            if (args.value("check-migration").isEmpty() || soakSeconds || benchmark || !media.isEmpty() || args.isSet("settings")) return 2;
            return checkMigration(args.value("check-migration"));
        }
#endif
        if (!QFileInfo(media).isFile()) { qCritical("Smoke test requires a fixture file"); return 2; }
        if (benchmark) QSettings().setValue("playbackSettings/quality", 1);
    }
    // Only the window that owns this edition moves or copies its profile. One that opened
    // because the running Player didn't answer leaves that to the next launch.
    if (!smoke && instance->owner() && !prepareProfile()) return 1;
#if defined(Q_OS_MACOS) || defined(Q_OS_LINUX)
    if (args.isSet("check-migration")) { qCritical("Migration rehearsal requires --headless"); return 2; }
    if (!smoke && !recoverInterruptedImport()) {
        QMessageBox::critical(nullptr, QObject::tr("Player"),
            QObject::tr("Couldn’t recover the interrupted import. Close other copies of Player and try again."));
        return 1;
    }
    const auto legacy = LegacyProfile::installed();
    if (!smoke && !qEnvironmentVariableIsSet("PLAYER_QT_IMPORT_PREFERENCES")
        && !qEnvironmentVariableIsSet("PLAYER_QT_IMPORT_HISTORY") && !qEnvironmentVariableIsSet("PLAYER_QT_IMPORT_PLAYBACK")
        && shouldOfferImport(legacy)) {
        QMessageBox prompt(QMessageBox::Question, QObject::tr("Welcome to Player"),
            QObject::tr("Bring your history and settings over from Player?"));
        prompt.setInformativeText(QObject::tr("Copy playback progress, bookmarks, themes and preferences. Your original Player data stays in place."));
        auto *copy = prompt.addButton(QObject::tr("Import from Player"), QMessageBox::AcceptRole);
        prompt.setDefaultButton(copy);
        prompt.addButton(QObject::tr("Start fresh"), QMessageBox::RejectRole);
        prompt.exec();
        if (prompt.clickedButton() == copy && importInstalledProfile(legacy) != 0) {
            QMessageBox::warning(nullptr, QObject::tr("Import failed"),
                QObject::tr("Player couldn’t import your profile. Your original files are unchanged. Reopen Player to try again or start fresh."));
            return 1;
        }
    }
    if (!smoke && qEnvironmentVariableIsSet("PLAYER_QT_IMPORT_PREFERENCES")) {
        QSettings destination;
        if (!importSwiftPreferences(qEnvironmentVariable("PLAYER_QT_IMPORT_PREFERENCES"), destination)) {
            qCritical("Could not import the copied Swift preferences");
            return 2;
        }
    }
#endif
    qmlRegisterType<QTimer>("PlayerNative", 1, 0, "ClockTimer");
    qmlRegisterType<VideoSurface>("PlayerNative", 1, 0, "VideoSurface");
    qmlRegisterType<AudioPalette>("PlayerNative", 1, 0, "AudioPalette");
    qmlRegisterType<AudioVisualizer>("PlayerNative", 1, 0, "AudioVisualizer");
    QOpenGLContext context;
    QOffscreenSurface surface;
    std::unique_ptr<QQuickRenderControl> control;
    if (offscreen) {
        context.setFormat(format);
        if (!context.create()) { qCritical("Cannot create offscreen GL context"); return 2; }
        surface.setFormat(context.format());
        surface.create();
        if (!context.makeCurrent(&surface)) { qCritical("Cannot bind offscreen GL context"); return 2; }
        control = std::make_unique<QQuickRenderControl>();
    }
#ifdef Q_OS_LINUX
    LinuxAppearance linuxAppearance;
#endif
    // Runs after everything below has stopped its programs.
    const auto removeFiles = qScopeGuard([] { MediaExtraction::removeFiles(500); });
    // Destroy mpv after the Quick window and before releasing the GL context.
    auto *images = new PreviewImages;
    TVmaze tvmaze;
    History history;
    Playback player(images, history, smoke);
    player.attachTVmaze(tvmaze);
    // A shorter minute for trying the sleep timer without waiting.
    if (const int minute = qEnvironmentVariableIntValue("PLAYER_QT_SLEEP_MINUTE_MS"); minute > 0) player.sleep.setMinute(minute);
    // A drive that takes this long to answer about each file, for trying what Player shows meanwhile.
    if (const int delay = qEnvironmentVariableIntValue("PLAYER_QT_DRIVE_DELAY_MS"); delay > 0)
        DriveQuestion::asking = [delay] { QThread::msleep(delay); };
    OnlineSubtitles onlineSubs(player, smoke);
    Preferences preferences(player);
    FinderTracking finder(player, smoke);
    Segments segments(player, smoke ? QString() : QStandardPaths::writableLocation(QStandardPaths::CacheLocation));
    AudioWaveform audioWave(player);
    SubtitleSync subtitleSync(player, audioWave);
    ClipExport exporter(player);
    QNetworkAccessManager updateNetwork;
    Updates updater(updateNetwork, smoke);
    QNetworkAccessManager modelNetwork;
    QString testHelper;
    if (smoke && qEnvironmentVariable("PLAYER_QT_TRANSCRIPTION_TEST") == "fixture")
        testHelper = app.applicationDirPath() + "/local-transcription-tests";
    TranscriptionModels transcriptionModels(modelNetwork, smoke ? settings.filePath("models") : Profile::models(), testHelper);
    auto translator = WhisperProtocol::executable("player-translate");
    if (smoke && qEnvironmentVariable("PLAYER_QT_TRANSLATION_TEST") == "fixture") {
        translator = app.applicationDirPath() + "/local-translation-tests";
#ifdef Q_OS_MACOS
        if (!QFileInfo::exists(translator)) translator = app.applicationDirPath() + "/../../../local-translation-tests";
#endif
    }
    const auto translationDir = smoke ? settings.filePath("models/Translation")
        : Profile::models() + "/Translation";
    TranscriptionModels translationModels(modelNetwork, translationDir, translator, ModelCatalog::translation());
    TranscriptionModels languageModels(modelNetwork, smoke ? settings.filePath("models/Languages") : Profile::models() + "/Languages", {},
                                       ModelCatalog::languages());
    LanguageDownload languageDetector(languageModels);
    SubtitleTurn turn;
    // The open video's record is in use, so its new subtitles go through the player.
    const auto keep = [&](const QString &video, const GeneratedSubtitle &track, const PlaybackRecord &saved) {
        return player.isOpen(video) ? player.keepGenerated(track) : SubtitleQueue::store(video, track, saved);
    };
    const auto detector = [&] { return languageDetector.detector(); };
    const SubtitleWork::Programs programs{testHelper, translator, smoke ? settings.filePath("transcriptions") : QString(),
                                          smoke ? settings.filePath("translations") : QString(), detector};
    SubtitleQueue subtitleQueue(transcriptionModels, translationModels, turn, {keep, {}, programs});
    OpenSubtitles openSubtitles(player, subtitleQueue, transcriptionModels, translationModels, turn, programs);
    SubtitleBatch subtitleBatch(subtitleQueue, transcriptionModels, translationModels, detector,
                                [](const QString &video) { return TVmaze::parse(video)["name"].toString(); });
    // What the user started comes before what Player prepares on its own. Quitting stops an export, which still says so
    // when the two others are already gone, so this stops listening before any of them goes.
    QObject jobs;
    const auto setBusy = [&] { segments.setBusy(exporter.running() || openSubtitles.work().creation.busy() || subtitleQueue.active()); };
    QObject::connect(&exporter, &ClipExport::changed, &jobs, setBusy);
    QObject::connect(&openSubtitles, &OpenSubtitles::changed, &jobs, setBusy);
    QObject::connect(&subtitleQueue, &SubtitleQueue::changed, &jobs, setBusy);
    // Playback comes first, then what the user started and Skip Intro. The search only reads what is left over.
    const auto pace = [&] {
        if (player.starving()) return LineSearch::Pace::Wait;
        return segments.working() || exporter.running() || openSubtitles.work().creation.busy() || subtitleQueue.active() ? LineSearch::Pace::Rest : LineSearch::Pace::Free;
    };
    const auto cache = HistoryStills::folder();
    LineSearch lineSearch({cache.isEmpty() ? QString() : QFileInfo(cache).path() + "/episode-lines",
                           [&](const QString &name, const QString &query) { return history.matches(name, query); }, TVmaze::parse, pace});
    // The same for all shows in History. Nobody reads hundreds of files because of the first letters of a name.
    LineSearch::Setup everywhere{cache.isEmpty() ? QString() : QFileInfo(cache).path() + "/episode-lines", {}, TVmaze::parse, pace};
    everywhere.eager = false;
    everywhere.perShow = 3;
    LineSearch historyLines(everywhere);
    const auto keepText = [&] {
        lineSearch.setHistory(history.videos());
        historyLines.setHistory(history.videos());
    };
    keepText();
    QObject::connect(&history, &History::changed, &lineSearch, keepText);
    const auto listEpisodes = [&] {
        // While another file opens, the list stays.
        if (player.mediaPath().isEmpty()) return;
        lineSearch.setEpisodes(QFileInfo(player.mediaPath()).absolutePath(), player.episodes);
        lineSearch.recheck();
    };
    QObject::connect(&player, &Playback::folderChanged, &lineSearch, listEpisodes);
    QObject::connect(&player, &Playback::mediaReady, &lineSearch, listEpisodes);
    QObject::connect(&player, &Playback::tracksChanged, &lineSearch, [&] {
        for (const auto &track : std::as_const(player.subtitleTracks))
            if (track.toMap()["selected"].toBool()) lineSearch.setLanguage(track.toMap()["lang"].toString());
        // There can be new ones among them.
        lineSearch.recheck();
    });
    QObject::connect(&player, &Playback::subtitleTimingChanged, &lineSearch, &LineSearch::recheck);
    QObject::connect(&subtitleQueue, &SubtitleQueue::listed, &lineSearch, &LineSearch::recheck);
    QObject::connect(&subtitleQueue, &SubtitleQueue::listed, &historyLines, &LineSearch::recheck);
    // Files can have changed while History was closed, and its cards read their folders again.
    QObject::connect(&history, &History::changed, &historyLines, &LineSearch::recheck);
    // Headless runs never register with the desktop or query file associations.
    const bool desktop = !smoke && app.platformName() != "offscreen" && app.platformName() != "minimal";
    if (desktop && WindowsIntegration::supported()) {
        WindowsIntegration::identifyProcess(dev);
        if (QFileInfo(app.applicationDirPath() + "/Player.version").isFile())
            WindowsIntegration(WindowsIntegration::userLocations()).ensure();
    }
    const auto defaultsFor = [desktop](DefaultPlayer::Kind kind) {
        return desktop ? DefaultPlayer::platform(kind) : DefaultPlayer::System{};
    };
    DefaultPlayer defaultPlayer(defaultsFor(DefaultPlayer::Kind::Video));
    DefaultPlayer defaultAudioPlayer(defaultsFor(DefaultPlayer::Kind::Audio));
    DefaultOffer defaultOffer(defaultPlayer, defaultAudioPlayer);
    LinuxIntegration appMenu(desktop ? LinuxIntegration::userLocations() : LinuxIntegration::Locations{});
    appMenu.ensure();
    // Making Player the default also adds it to the menu.
    for (auto *defaults : {&defaultPlayer, &defaultAudioPlayer})
        QObject::connect(defaults, &DefaultPlayer::changed, &appMenu, &LinuxIntegration::changed);
#ifdef Q_OS_LINUX
    AudioPreviews previews(QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation));
    QObject::connect(&player, &Playback::mediaReady, &appMenu, [&] {
        const QFileInfo file(player.mediaPath());
        if (appMenu.installed() && audioSuffixes().contains(file.suffix().toLower())) previews.add(file.absolutePath());
    });
#endif
    QQmlEngine engine;
#ifdef Q_OS_LINUX
    engine.rootContext()->setContextProperty("linuxAppearance", &linuxAppearance);
#endif
    engine.addImageProvider("frames", images);
    auto *stills = new HistoryStills;
    engine.addImageProvider("history", stills);
    engine.addImageProvider("tvmaze", new TVmazeImages(tvmaze.cacheDirectory()));
    // Outstanding image responses can retain the provider past engine teardown.
    // Drain it after the window closes, while Qt's JPEG plugin is still loaded.
    const auto drainStills = qScopeGuard([stills] { stills->shutdown(); });
    std::unique_ptr<QQuickWindow> window(offscreen ? new QQuickWindow(control.get()) : new QQuickWindow);
    QObject::connect(&engine, &QQmlEngine::quit, &app, [&window] {
        QuitKey::leaveField(*window);
        QCoreApplication::quit();
    });
    window->setFormat(format);
    if (offscreen) window->setGraphicsDevice(QQuickGraphicsDevice::fromOpenGLContext(&context));
    window->setMinimumSize({320, 200});
    if (smoke) window->resize(800, 546);
    Shell shell(*window, player, smoke);
    engine.rootContext()->setContextProperty("updater", &updater);
    QFile notes(":/RELEASES.md");
    if (!notes.open(QIODevice::ReadOnly)) qWarning("Missing release notes");
    engine.rootContext()->setContextProperty("releaseNotes", ReleaseNote::rows(ReleaseNote::parse(notes.readAll())));
    engine.rootContext()->setContextProperty("appMenu", &appMenu);
    engine.rootContext()->setContextProperty("defaultPlayer", &defaultPlayer);
    engine.rootContext()->setContextProperty("defaultAudioPlayer", &defaultAudioPlayer);
    engine.rootContext()->setContextProperty("defaultOffer", &defaultOffer);
    engine.rootContext()->setContextProperty("onlineSubs", &onlineSubs);
    engine.rootContext()->setContextProperty("transcriptionModels", &transcriptionModels);
    // The interface follows the open video's jobs, which can change places with the queue's.
    const auto offerJobs = [&] {
        auto &work = openSubtitles.work();
        engine.rootContext()->setContextProperty("transcription", &work.transcription);
        engine.rootContext()->setContextProperty("subtitleTranslation", &work.translation);
        engine.rootContext()->setContextProperty("creation", &work.creation);
    };
    offerJobs();
    QObject::connect(&openSubtitles, &OpenSubtitles::traded, &engine, offerJobs);
    engine.rootContext()->setContextProperty("openSubtitles", &openSubtitles);
    engine.rootContext()->setContextProperty("translationModels", &translationModels);
    engine.rootContext()->setContextProperty("languageModels", &languageModels);
    engine.rootContext()->setContextProperty("subtitleQueue", &subtitleQueue);
    engine.rootContext()->setContextProperty("subtitleBatch", &subtitleBatch);
    engine.rootContext()->setContextProperty("tvmaze", &tvmaze);
    engine.rootContext()->setContextProperty("historyModel", &history);
    engine.rootContext()->setContextProperty("nav", &player.navigation);
    engine.rootContext()->setContextProperty("abLoop", &player.abLoop);
    engine.rootContext()->setContextProperty("prefs", &preferences);
    engine.rootContext()->setContextProperty("playback", &player);
    engine.rootContext()->setContextProperty("sleepTimer", &player.sleep);
    engine.rootContext()->setContextProperty("shell", &shell);
    engine.rootContext()->setContextProperty("headless", offscreen);
    engine.rootContext()->setContextProperty("finderTracking", &finder);
    engine.rootContext()->setContextProperty("segments", &segments);
    engine.rootContext()->setContextProperty("subtitleSync", &subtitleSync);
    engine.rootContext()->setContextProperty("lineSearch", &lineSearch);
    engine.rootContext()->setContextProperty("historyLines", &historyLines);
    engine.rootContext()->setContextProperty("audioWave", &audioWave);
    engine.rootContext()->setContextProperty("clips", &exporter);
    QQmlComponent style(&engine, QUrl("qrc:/InterfaceStyle.qml"));
    std::unique_ptr<QObject> interfaceStyle(style.create());
    if (!interfaceStyle) { qCritical().noquote() << style.errorString(); return 2; }
    engine.rootContext()->setContextProperty("ui", interfaceStyle.get());
    // Everything is saved by now. The next Player may start at once, even while this one is still cleaning up.
    const auto quit = [&instance](int code) {
        instance.reset();
        Quitting::limit(code);
        return code;
    };
    // A start into History shows its window first. With a file, the video comes first.
    bool early = !smoke && media.isEmpty() && !args.isSet("settings") && !history.empty();
#ifdef Q_OS_MACOS
    if (args.isSet("continue-last")) early = false;
#endif
    engine.addImageProvider("mark", new StartMark);
    std::unique_ptr<QQuickItem> startScreen;
    if (early) {
        QQmlComponent screen(&engine, QUrl("qrc:/StartScreen.qml"));
        startScreen.reset(qobject_cast<QQuickItem *>(screen.create()));
        if (!startScreen) qWarning().noquote() << screen.errorString();
    }
    Startup startup(*window, std::move(startScreen));
    QQmlComponent component(&engine);
    component.loadUrl(QUrl("qrc:/Player.qml"), early ? QQmlComponent::Asynchronous : QQmlComponent::PreferSynchronous);
    // The cards need their folders. Reading those begins before there are cards, but the first picture comes first.
    bool begun = false;
    const auto readFolders = [&] {
        if (begun) return;
        begun = true;
        history.setNeedsProgress(tvmaze.needsProgress());
        history.refresh();
    };
    if (early) {
        QObject::connect(window.get(), &QQuickWindow::frameSwapped, &startup, [&readFolders] { readFolders(); }, Qt::SingleShotConnection);
        QObject::connect(&startup, &Startup::dropped, &app, [&app](const QUrl &file) { app.open(file); });
        const auto wanted = [&] {
#ifdef Q_OS_LINUX
            // Until the desktop has said whether it's dark, the window could have the wrong color.
            if (interfaceStyle->property("mode").toInt() == 0 && !linuxAppearance.known()) return false;
#endif
            return !app.hasFile();
        };
        const auto show = [&] {
            window->setTitle(QGuiApplication::applicationDisplayName());
            window->setColor(interfaceStyle->property("background").value<QColor>());
            shell.showWindow();
        };
        if (!startup.open(wanted, show, [&component] { return !component.isLoading(); })) return quit(0);
        // The rest loads in one go. In the background, each step that needs this thread would wait for the next picture.
        if (component.isLoading()) component.loadUrl(component.url(), QQmlComponent::PreferSynchronous);
    }
    // DesktopMedia comes later: a key that has opened Player only waits for the last video while its folder is being read.
    readFolders();
    std::unique_ptr<QObject> object(component.create());
    auto *ui = qobject_cast<QQuickItem *>(object.get());
    if (!ui) { qCritical().noquote() << component.errorString(); return 2; }
    ui->setParentItem(window->contentItem());
    DesktopMedia desktopMedia(player, *window, smoke ? nullptr : &DesktopMediaBackend::create);
    // A media key can leave a video while another app is in front.
    QObject::connect(&openSubtitles, &OpenSubtitles::askingChanged, &desktopMedia, [&] { if (openSubtitles.asking()) desktopMedia.bringForward(); });
    std::unique_ptr<DesktopMenus> menus;
    // A video that arrived meanwhile comes first.
    const bool arrived = app.hasFile();
    if (!smoke) {
        menus = std::make_unique<DesktopMenus>(*window, *ui, player);
        app.attach(player, *window);
    }
    // The menu bar on Linux and Windows takes the top of the window while it shows.
    // The bar goes with the menus, before the window closes.
    QPointer<QQuickItem> menuBar = menus ? menus->strip() : nullptr;
    const auto fit = [&window, ui, menuBar] {
        const qreal top = menuBar ? menuBar->height() : 0;
        ui->setY(top);
        ui->setSize(QSizeF(window->width(), window->height() - top));
    };
    fit();
    QObject::connect(window.get(), &QWindow::widthChanged, ui, fit);
    QObject::connect(window.get(), &QWindow::heightChanged, ui, fit);
    if (menuBar) QObject::connect(menuBar.get(), &QQuickItem::heightChanged, ui, fit);
    if (!media.isEmpty()) player.open(media);
#ifdef Q_OS_MACOS
    if (args.isSet("continue-last")) desktopMedia.continueLast();
#endif
    std::unique_ptr<UiWatchdog> watchdog;
    const auto stallLog = qEnvironmentVariable("PLAYER_QT_STALL_LOG");
    if (!stallLog.isEmpty())
        watchdog = std::make_unique<UiWatchdog>(stallLog, ui);
    // Headless runs keep their own notes, so they never touch the folders of the Player you use.
    JobFolder::notes = qEnvironmentVariable("PLAYER_QT_JOB_NOTES", smoke ? settings.filePath("jobs") : Profile::jobNotes());
    // Nothing waits for this, not even quitting, because a drive may take long to answer.
    std::thread(JobFolder::removeAbandoned).detach();
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &player, [&player] {
        player.settledPosition();
        player.save(true);
    });
    if (offscreen) return quit(neverSilent([&] {
        return runSmoke(context, surface, *control, *window, *ui, player, args.value("capture"), soakSeconds, benchmark);
    }));
    if (window->isVisible()) startup.handOver(arrived ? nullptr : ui->findChild<QQuickItem *>("historyHome"));
    else shell.showWindow();
    if (args.isSet("settings")) QMetaObject::invokeMethod(ui, "openSettings");
    if (presentationTest) return quit(neverSilent([&] { return runPresentationSmoke(*window, *ui, player); }));
    return quit(app.exec());
}
#include "main.moc"
