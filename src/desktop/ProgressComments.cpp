#include "ProgressComments.h"
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSettings>
#include <algorithm>
#include <utility>

static const auto key = QStringLiteral("finder/unwritten");

ProgressComments::ProgressComments(Write write, bool enabled) : write(std::move(write)), enabled(enabled) {
    queue.setMaxThreadCount(1);
    const auto left = QJsonDocument::fromJson(QSettings().value(key).toByteArray()).array();
    if (left.isEmpty()) return;
    const QMutexLocker lock(&mutex);
    if (enabled) for (const auto &entry : left) entries.append({entry[0].toString(), entry[1].toInt(), true});
    if (entries.isEmpty()) note();
    else start();
}

ProgressComments::~ProgressComments() { queue.waitForDone(); }

void ProgressComments::setEnabled(bool value) {
    const QMutexLocker lock(&mutex);
    ++generation;
    enabled = value;
    denied = false;
    last = {};
    if (entries.isEmpty()) return;
    entries.clear();
    note();
}

void ProgressComments::add(const QString &path, int percent) {
    if (percent < 1) return;
    const QMutexLocker lock(&mutex);
    if (!enabled || denied) return;
    if (const auto at = find(path); at >= 0) {
        if (entries[at].percent == percent && !entries[at].away) return;
        entries[at] = {path, percent};
    } else if (last.path == path && last.percent == percent) return;
    else entries.append({path, percent});
    note();
    start();
}

void ProgressComments::start() {
    if (std::exchange(working, true)) return;
    queue.start([this] { work(); });
}

void ProgressComments::work() {
    for (;;) {
        Entry entry;
        unsigned started;
        {
            const QMutexLocker lock(&mutex);
            const auto next = std::find_if(entries.cbegin(), entries.cend(), [](const Entry &one) { return !one.away; });
            if (next == entries.cend()) {
                working = false;
                return;
            }
            entry = *next;
            started = generation;
        }
        const bool away = entry.old && !QFileInfo::exists(entry.path);
        const auto result = away ? Result{} : write(entry.path, entry.percent);
        const QMutexLocker lock(&mutex);
        if (generation != started) continue;
        // It stays while its drive is away, and when there is a newer percentage by now.
        if (const auto at = find(entry.path); entries[at].percent == entry.percent) {
            if (away) entries[at].away = true;
            else entries.removeAt(at);
        }
        if (result.ok) last = entry;
        denied = result.denied;
        if (denied) entries.clear();
        note();
        if (!away) QMetaObject::invokeMethod(this, [this, result, started] { if (generation == started) emit written(result); });
    }
}

void ProgressComments::note() const {
    if (entries.isEmpty()) {
        QSettings().remove(key);
        return;
    }
    QJsonArray left;
    for (const auto &entry : entries) left.append(QJsonArray{entry.path, entry.percent});
    QSettings().setValue(key, QJsonDocument(left).toJson(QJsonDocument::Compact));
}

qsizetype ProgressComments::find(const QString &path) const {
    const auto at = std::find_if(entries.cbegin(), entries.cend(), [&](const Entry &one) { return one.path == path; });
    return at == entries.cend() ? -1 : at - entries.cbegin();
}
