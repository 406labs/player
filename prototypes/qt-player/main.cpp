#include "Playback.h"
#include "Smoke.h"
#include "VideoSurface.h"
#include <QApplication>
#include <QCommandLineParser>
#include <QFileInfo>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickGraphicsDevice>
#include <QQuickRenderControl>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <clocale>

class Shell : public QObject {
    Q_OBJECT
public:
    Shell(QQuickWindow &window, bool hidden) : window(window), hidden(hidden) {}
    QQuickItem *ui = nullptr;
    Q_INVOKABLE bool startDrag(int edges, QPoint global) {
        dragEdges = Qt::Edges::fromInt(edges);
        dragStart = global;
        dragRect = window.geometry();
        if (hidden) return false;
        return dragEdges ? window.startSystemResize(dragEdges) : window.startSystemMove();
    }
    Q_INVOKABLE void dragTo(QPoint global) {
        // Fallback for platforms without a native move or resize operation.
        const QPoint delta = global - dragStart;
        QRect rect = dragRect;
        if (!dragEdges) rect.translate(delta);
        if (dragEdges & Qt::LeftEdge)
            rect.setLeft(qMin(rect.left() + delta.x(), rect.right() - window.minimumWidth() + 1));
        if (dragEdges & Qt::RightEdge)
            rect.setWidth(qMax(window.minimumWidth(), rect.width() + delta.x()));
        if (dragEdges & Qt::TopEdge)
            rect.setTop(qMin(rect.top() + delta.y(), rect.bottom() - window.minimumHeight() + 1));
        if (dragEdges & Qt::BottomEdge)
            rect.setHeight(qMax(window.minimumHeight(), rect.height() + delta.y()));
        window.setGeometry(rect);
    }
    Q_INVOKABLE void togglePip() {
        if (!ui) return;
        const bool entering = !ui->property("compact").toBool();
        if (entering) {
            previousState = window.windowState();
            if (previousState != Qt::WindowNoState) window.setWindowState(Qt::WindowNoState);
            previous = window.geometry();
            window.setFlag(Qt::WindowStaysOnTopHint, true);
            window.resize(380, 260);
        } else {
            window.setFlag(Qt::WindowStaysOnTopHint, false);
            window.setGeometry(previous);
        }
        ui->setProperty("compact", entering);
        if (!entering && previousState != Qt::WindowNoState) window.setWindowState(previousState);
        if (!hidden) window.show();
    }
    Q_INVOKABLE void toggleFullscreen() {
        if (ui->property("compact").toBool()) togglePip();
        window.setWindowState(window.windowState() == Qt::WindowFullScreen ? Qt::WindowNoState : Qt::WindowFullScreen);
    }
    Q_INVOKABLE void restore() {
        if (ui->property("compact").toBool()) togglePip();
        else if (window.windowState() == Qt::WindowFullScreen) toggleFullscreen();
    }
private:
    QQuickWindow &window;
    bool hidden;
    Qt::WindowState previousState = Qt::WindowNoState;
    Qt::Edges dragEdges;
    QPoint dragStart;
    QRect previous, dragRect;
};

int main(int argc, char **argv) {
    // Keep the smoke process out of the Dock, including during QApplication startup.
    for (int i = 1; i < argc; ++i)
        if (QByteArray(argv[i]) == "--headless") qputenv("QT_MAC_DISABLE_FOREGROUND_APPLICATION_TRANSFORM", "1");
    QSurfaceFormat format;
#ifdef Q_OS_MACOS
    format.setVersion(4, 1);
    format.setProfile(QSurfaceFormat::CoreProfile);
#endif
    format.setDepthBufferSize(24);
    format.setStencilBufferSize(8);
    QSurfaceFormat::setDefaultFormat(format);
    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
    QApplication app(argc, argv);
    std::setlocale(LC_NUMERIC, "C");
    app.setOrganizationName("PlayerPrototype");
    app.setApplicationName("PlayerQt");
    QCommandLineParser args;
    args.addHelpOption();
    args.addOption({"headless", "Run the graphics smoke test with an offscreen scene."});
    args.addOption({"capture", "Save a smoke-test frame to this path.", "png"});
    args.addPositionalArgument("media", "Local media file.", "[media]");
    args.process(app);
    const bool smoke = args.isSet("headless");
    const QString media = args.positionalArguments().value(0);
    QTemporaryDir settings;
    if (smoke) {
        if (!settings.isValid() || !QFileInfo(media).isFile()) { qCritical("Smoke test requires a fixture file"); return 2; }
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    }
    qmlRegisterType<VideoSurface>("PlayerPrototype", 1, 0, "VideoSurface");
    QOpenGLContext context;
    QOffscreenSurface surface;
    std::unique_ptr<QQuickRenderControl> control;
    if (smoke) {
        context.setFormat(format);
        if (!context.create()) { qCritical("Cannot create offscreen GL context"); return 2; }
        surface.setFormat(context.format());
        surface.create();
        if (!context.makeCurrent(&surface)) { qCritical("Cannot bind offscreen GL context"); return 2; }
        control = std::make_unique<QQuickRenderControl>();
    }
    // Destroy mpv after the Quick window and before releasing the GL context.
    auto *images = new PreviewImages;
    Playback player(images, smoke);
    QQmlEngine engine;
    engine.addImageProvider("frames", images);
    std::unique_ptr<QQuickWindow> window(smoke ? new QQuickWindow(control.get()) : new QQuickWindow);
    window->setFormat(format);
    if (smoke) window->setGraphicsDevice(QQuickGraphicsDevice::fromOpenGLContext(&context));
    window->setTitle("Player");
    QObject::connect(&player, &Playback::changed, window.get(), [&] {
        const QString title = player.title.isEmpty() ? "Player" : player.title;
        if (window->title() != title) window->setTitle(title);
    });
    window->resize(800, 546);
    window->setMinimumSize({320, 200});
    Shell shell(*window, smoke);
    engine.rootContext()->setContextProperty("playback", &player);
    engine.rootContext()->setContextProperty("shell", &shell);
    QQmlComponent component(&engine, QUrl("qrc:/Player.qml"));
    std::unique_ptr<QObject> object(component.create());
    shell.ui = qobject_cast<QQuickItem *>(object.get());
    if (!shell.ui) { qCritical().noquote() << component.errorString(); return 2; }
    shell.ui->setParentItem(window->contentItem());
    shell.ui->setSize(window->size());
    QObject::connect(window.get(), &QWindow::widthChanged, shell.ui, &QQuickItem::setWidth);
    QObject::connect(window.get(), &QWindow::heightChanged, shell.ui, &QQuickItem::setHeight);
    if (!media.isEmpty()) player.open(media);
    if (smoke) return runSmoke(context, surface, *control, *window, *shell.ui, player, args.value("capture"));
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &player, &Playback::save);
    window->show();
    return app.exec();
}
#include "main.moc"
