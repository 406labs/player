#include "WhisperProtocol.h"
#include <QCoreApplication>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>

#define CHECK(test) do { if (!(test)) { qCritical("Failure at %d: %s", __LINE__, #test); return 1; } } while (0)

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    CHECK(app.arguments().size() == 2);
    QTemporaryDir dir;
    CHECK(dir.isValid());
    const auto probe = [&](QByteArray request, const QString &expected) {
        QProcess child;
        child.setWorkingDirectory(dir.path());
        child.start(app.arguments().at(1), QStringList{});
        if (!child.waitForStarted()) return false;
        child.write(request);
        child.closeWriteChannel();
        if (!child.waitForFinished(10000) || child.exitStatus() != QProcess::NormalExit || child.exitCode() == 0)
            return false;
        WhisperProtocol::Reader reader;
        return reader.feed(child.readAllStandardOutput()) && reader.finished() && reader.error == expected &&
               !QFile::exists(dir.filePath("result.srt"));
    };
    CHECK(probe("bad json\n", "request"));
    CHECK(probe(R"({"action":"probe","model":"missing.bin"})", "model"));
    QFile bad(dir.filePath("invalid.bin"));
    CHECK(bad.open(QFile::WriteOnly) && bad.write("not a model") > 0);
    bad.close();
    CHECK(probe(R"({"action":"probe","model":"invalid.bin"})", "model"));
    WhisperProtocol::Reader reader;
    CHECK(reader.feed("{\"event\":\"prog") && !reader.finished());
    CHECK(reader.feed("ress\",\"pass\":1,\"percent\":25}\n") && reader.percent == 25 && reader.pass == 1);
    CHECK(reader.progress(false) == .25 && reader.progress(true) == .125);
    CHECK(reader.feed("{\"event\":\"progress\",\"pass\":2,\"percent\":0}\n") && reader.progress(true) == .5);
    CHECK(reader.feed("{\"event\":\"progress\",\"pass\":2,\"percent\":100}\n") && reader.progress(true) == 1);
    CHECK(reader.speakers < 0 && reader.feed("{\"event\":\"speakers\",\"percent\":40}\n") && reader.speakers == 40);
    CHECK(reader.feed("{\"event\":\"done\",\"language\":\"ja\"}\r\n") && reader.finished() && reader.language == "ja");
    CHECK(!reader.feed("{\"event\":\"done\"}\n"));
    for (const QByteArray &line : QList<QByteArray>{"[1]\n", "oops\n", "{\"event\":\"unknown\"}\n",
            "{\"event\":\"progress\",\"pass\":1,\"percent\":101}\n",
            "{\"event\":\"speakers\",\"percent\":10}\n", QByteArray(20000, 'x')}) {
        WhisperProtocol::Reader invalid;
        CHECK(!invalid.feed(line));
    }
    QProcess pending;
    pending.setWorkingDirectory(dir.path());
    pending.start(app.arguments().at(1), QStringList{});
    CHECK(pending.waitForStarted());
    pending.kill();
    CHECK(pending.waitForFinished() && !QFile::exists(dir.filePath("result.srt")));
    return 0;
}
