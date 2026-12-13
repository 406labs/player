#pragma once

#include <QCoreApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QQuickItem>
#include <QSemaphore>
#include <QThread>
#include <QTimer>
#include <atomic>
#include <memory>

// Optional diagnostics for freezes that recover before the OS records a hang.
// Sample QML on the GUI thread only. The writer must work while that thread
// is blocked, including when the user force-quits before a timer can run.
class UiWatchdog {
public:
    UiWatchdog(const QString &path, QQuickItem *settings) {
        QObject::connect(&pulse, &QTimer::timeout, &pulse, [this, settings] {
            page = settings && settings->isVisible() ? settings->property("page").toInt() : -1;
            ++beats;
        });
        pulse.start(250);
        writer.reset(QThread::create([this, path] {
            QFile log(path);
            if (!log.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
                qWarning("Cannot open UI stall log");
                return;
            }
            auto record = [&](const char *event, qint64 gap) {
                const auto line = QStringLiteral("%1 pid=%2 %3 gap_ms=%4 last_settings_page=%5\n")
                    .arg(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs))
                    .arg(QCoreApplication::applicationPid()).arg(event).arg(gap).arg(page.load());
                log.write(line.toUtf8());
                log.flush();
            };
            record("start", 0);
            QElapsedTimer elapsed;
            elapsed.start();
            unsigned previous = 0;
            bool stalled = false;
            while (!stop.tryAcquire(1, 250)) {
                const unsigned current = beats.load();
                if (previous != current) {
                    if (stalled) record("recovered", elapsed.elapsed());
                    stalled = false;
                    previous = current;
                    elapsed.restart();
                } else if (!stalled && elapsed.elapsed() >= 2000) {
                    record("stalled", elapsed.elapsed());
                    stalled = true;
                }
            }
            record("stop", elapsed.elapsed());
        }));
        writer->start();
    }
    ~UiWatchdog() {
        stop.release();
        writer->wait();
    }
private:
    QTimer pulse;
    std::atomic<int> page{-1};
    std::atomic<unsigned> beats{0};
    QSemaphore stop;
    std::unique_ptr<QThread> writer;
};
