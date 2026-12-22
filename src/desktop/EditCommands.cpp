#include "EditCommands.h"
#include <QAction>
#include <QObject>
#include <QMenu>

static bool handles(QObject *object, const char *method) {
    return object && object->metaObject()->indexOfMethod((QByteArray(method) + "()").constData()) >= 0;
}

void addEditCommands(QMenu &edit, const std::function<QObject *()> &target,
                     const std::function<QAction *(const QString &, const QString &, std::function<void()>)> &add) {
    const QString primary = QObject::tr("Ctrl+");
    const auto command = [&](const QString &text, const QString &keys, const char *method) {
        auto *action = add(text, primary + keys, [target, method] {
            if (auto *object = target(); handles(object, method)) QMetaObject::invokeMethod(object, method);
        });
        QObject::connect(&edit, &QMenu::aboutToShow, action, [action, target, method] {
            action->setEnabled(handles(target(), method));
        });
    };
    command(QObject::tr("Undo"), "Z", "undo");
    command(QObject::tr("Redo"), "Shift+Z", "redo");
    edit.addSeparator();
    command(QObject::tr("Cut"), "X", "cut");
    command(QObject::tr("Copy"), "C", "copy");
    command(QObject::tr("Paste"), "V", "paste");
    command(QObject::tr("Select All"), "A", "selectAll");
}
