// Finds calls to mpv that wait for its answer without MpvCalls.h.
#include <QDebug>
#include <QDirIterator>
#include <QFile>
#include <QRegularExpression>

#define CHECK(test, ...) do { if (!(test)) { qCritical() << "Failure at" << __LINE__ << #test __VA_ARGS__; return 1; } } while (false)

namespace {
// Without a time to wait, mpv_wait_event() returns at once.
const QRegularExpression waits(R"(\bmpv_((get|set|del)_property(_string|_osd_string)?|command(_string|_ret|_node)?|wait_async_requests)\s*\(|)"
                               R"(\bmpv_wait_event\s*\((?!.*, 0\)))");
// These make them themselves, read files for mpv in a thread of their own, or only check Player.
const QStringList allowed{"MpvCalls.h", "DriveStream.cpp", "Smoke.cpp", "RenderBenchmark.h"};
}

int main(int argc, char **argv) {
    CHECK(argc == 2);
    for (const char *line : {"mpv_get_property(mpv, name, format, data)", "if (mpv_command (mpv, args) < 0)", "mpv_wait_event(reader, limit)", "mpv_set_property_string(mpv, a, b)"})
        CHECK(waits.match(line).hasMatch(), << line);
    for (const char *line : {"mpv_get_property_async(mpv, 0, name, format)", "mpv_command_async(mpv, 0, args)", "mpv_wait_event(mpv, 0)", "mpvGet(mpv, name, format, data)", "mpv_set_option_string(mpv, a, b)"})
        CHECK(!waits.match(line).hasMatch(), << line);
    int files = 0, found = 0;
    for (QDirIterator all(argv[1], {"*.cpp", "*.h", "*.mm"}, QDir::Files, QDirIterator::Subdirectories); all.hasNext();) {
        QFile file(all.next());
        const auto name = all.fileName();
        if (allowed.contains(name) || name.endsWith("Tests.cpp")) continue;
        CHECK(file.open(QFile::ReadOnly), << name);
        ++files;
        for (int line = 1; !file.atEnd(); ++line) {
            if (!waits.match(QString::fromUtf8(file.readLine())).hasMatch()) continue;
            qCritical().noquote() << name + ':' + QString::number(line) << "waits for mpv. Use MpvCalls.h, so that it takes pictures meanwhile.";
            ++found;
        }
    }
    CHECK(files > 100, << files);
    CHECK(!found);
}
