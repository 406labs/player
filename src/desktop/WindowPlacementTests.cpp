#include "WindowPlacement.h"
#include <QDebug>
#include <QGuiApplication>
#include <QScreen>
#include <QSettings>
#include <QTemporaryDir>
#include <QWindow>

#define CHECK(test) do { if (!(test)) { qCritical() << __LINE__ << #test; return 1; } } while (false)

int main(int argc, char **argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    QTemporaryDir dir;
    CHECK(dir.isValid());
    app.setOrganizationName("PlayerTests");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
    const auto area = app.primaryScreen()->availableGeometry();
    const QSize minimum(320, 200);
    QWindow window;
    window.setMinimumSize(minimum);
    CHECK(!WindowPlacement::restore(window, false));
    CHECK(window.size() == QSize(1120, 740).boundedTo(area.size() - QSize(32, 56)).expandedTo(minimum));

    const QSize size(510, 310);
    const auto position = area.topLeft() + QPoint(47, 61);
    window.create();
    window.resize(size);
    window.setFramePosition(position);
    WindowPlacement placement;
    placement.remember(window, false);
    for (auto state : {Qt::WindowFullScreen, Qt::WindowMaximized, Qt::WindowMinimized}) {
        window.setWindowState(state);
        window.setGeometry(area);
        placement.remember(window, false);
    }
    window.setWindowState(Qt::WindowNoState);
    for (auto compact : {QSize(400, 225), QSize(360, 112)}) {
        window.resize(compact);
        placement.remember(window, true);
    }
    placement.save(false);

    QWindow reopened;
    reopened.setMinimumSize(minimum);
    CHECK(WindowPlacement::restore(reopened, false) == position);
    CHECK(reopened.windowState() == Qt::WindowNoState);
    CHECK(reopened.size() == size);
    CHECK(reopened.framePosition() == position);

    QSettings settings;
    settings.beginGroup("mainWindow");
    settings.setValue("screen", "disconnected");
    settings.setValue("position", QPoint(-2500, -800));
    settings.setValue("size", area.size() * 2);
    WindowPlacement::restore(reopened, false);
    CHECK(area.contains(reopened.frameGeometry()));
    CHECK(reopened.frameGeometry().size() == area.size());

    placement.save(false);
    settings.setValue("area", area.translated(100, 0));
    WindowPlacement::restore(reopened, false);
    CHECK(area.contains(reopened.frameGeometry()));
    CHECK(reopened.framePosition() != position);
    CHECK(reopened.size() == size);

    placement.save(false);
    settings.setValue("size", QSize(1, 1));
    settings.setValue("position", area.bottomRight());
    WindowPlacement::restore(reopened, false);
    CHECK(reopened.size() == minimum);
    CHECK(area.contains(reopened.frameGeometry()));

    placement.save(false);
    const auto before = reopened.framePosition();
    CHECK(!WindowPlacement::restore(reopened, true));
    CHECK(reopened.size() == size);
    CHECK(reopened.framePosition() == before);
    placement.save(true);
    CHECK(!settings.contains("position"));
}
