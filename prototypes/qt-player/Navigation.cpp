#include "Navigation.h"
#include "Playback.h"
#include <QRegularExpression>
#include <QTextBoundaryFinder>
#include <algorithm>
#include <cmath>

namespace {
constexpr double tolerance = .1;
double when(const QVariant &item) { return item.toMap().value("time").toDouble(); }
QString title(const QVariant &item) { return item.toMap().value("label").toString(); }

QString clean(QString text) {
    text = text.simplified();
    if (text.size() <= 80) return text;
    // Count visible characters so truncation cannot split an emoji or accented letter.
    QTextBoundaryFinder letters(QTextBoundaryFinder::Grapheme, text);
    for (int i = 0; i < 79; ++i) if (letters.toNextBoundary() < 0) return text;
    const auto end = letters.position();
    return letters.toNextBoundary() < text.size() ? text.left(end).trimmed() + "…" : text;
}

int duplicate(const QVariantList &items, double time, int except = -1) {
    for (int i = 0; i < items.size(); ++i)
        if (i != except && std::abs(when(items[i]) - time) < tolerance) return i;
    return -1;
}
void sortByTime(QVariantList &items) {
    std::sort(items.begin(), items.end(), [](const QVariant &a, const QVariant &b) { return when(a) < when(b); });
}
}

Navigation::Navigation(Playback &p) : QObject(&p), player(p) {
    connect(&p, &Playback::mediaReady, this, &Navigation::load);
    connect(&p, &Playback::mediaChanging, this, [this] {
        ready = false;
        visited = -1;
        removed.clear();
        chapters.clear();
        emit chaptersChanged();
        emit bookmarksChanged();
    });
    connect(&p, &Playback::seekRequested, this, [this] { visited = -1; });
}

void Navigation::load() {
    chapters.clear();
    mpv_node node{};
    if (mpv_get_property(player.handle(), "chapter-list", MPV_FORMAT_NODE, &node) >= 0) {
        if (node.format == MPV_FORMAT_NODE_ARRAY) for (int i = 0; i < node.u.list->num; ++i) {
            const auto &item = node.u.list->values[i];
            if (item.format != MPV_FORMAT_NODE_MAP) continue;
            double time = -1;
            QString name;
            for (int j = 0; j < item.u.list->num; ++j) {
                const auto &value = item.u.list->values[j];
                const QByteArray key(item.u.list->keys[j]);
                if (key == "time" && value.format == MPV_FORMAT_DOUBLE) time = value.u.double_;
                if (key == "title" && value.format == MPV_FORMAT_STRING) name = QString::fromUtf8(value.u.string).trimmed();
            }
            // mpv can shift a chapter at zero slightly negative when rebasing AAC priming.
            if (!std::isfinite(time) || time < -tolerance) continue;
            time = std::max(0., time);
            if (name.isEmpty() || name.compare("(unnamed)", Qt::CaseInsensitive) == 0) name = tr("Chapter %1").arg(i+1);
            chapters.append(QVariantMap{{"time", time}, {"label", name}});
        }
        mpv_free_node_contents(&node);
    }
    QVariantList items;
    for (const auto &mark : std::as_const(player.record.bookmarks)) {
        const double time = when(mark);
        if (std::isfinite(time) && time >= 0 && duplicate(items, time) < 0)
            items.append(QVariantMap{{"time", time}, {"label", clean(title(mark))}});
    }
    sortByTime(items);
    player.record.bookmarks = items;
    ready = true;
    emit chaptersChanged();
    emit bookmarksChanged();
}

QVariantList Navigation::bookmarks() const {
    return ready ? player.record.bookmarks : QVariantList{};
}
int Navigation::chapterAt(double time) const {
    for (int i = int(chapters.size()) - 1; i >= 0; --i)
        if (when(chapters[i]) <= time) return i;
    return -1;
}
QString Navigation::chapterTitle(double time) const { return title(chapters.value(chapterAt(time))); }
void Navigation::chapter(int direction) {
    if (direction > 0) {
        for (const auto &item : std::as_const(chapters))
            if (when(item) > player.position + .1) return jump(when(item));
    } else {
        for (auto it = chapters.crbegin(); it != chapters.crend(); ++it)
            if (when(*it) < player.position - 1) return jump(when(*it));
    }
}
void Navigation::frame(int direction) {
    if (!player.loaded || !player.hasVideo || player.scrubbing) return;
    int pause = 1;
    if (!player.paused && mpv_set_property(player.handle(), "pause", MPV_FORMAT_FLAG, &pause) < 0) return;
    player.cancelScrubAndSeek();
    player.clearCompletion();
    player.paused = true;
    const bool back = direction < 0;
    emit player.indicatorRequested(back ? "previous" : "next", back ? tr("Previous frame") : tr("Next frame"), -1);
    if (back) player.prepareBackstep();
    player.command({back ? "frame-back-step" : "frame-step"});
    emit player.changed();
}
void Navigation::jump(double time) {
    if (!player.loaded || !std::isfinite(time) || time < 0 || time > player.duration) return;
    player.seek(time);
    player.save();
}

double Navigation::parseTime(const QString &text) const {
    const auto parts = text.trimmed().split(':');
    if (parts.size() > 3) return -1;
    static const QRegularExpression invalid("[^0-9.]");
    double time = 0;
    for (int i = 0; i < parts.size(); ++i) {
        bool ok = false;
        const double part = parts[i].toDouble(&ok);
        if (!ok || parts[i].contains(invalid) || (i > 0 && part >= 60) ||
            (i + 1 < parts.size() && std::floor(part) != part)) return -1;
        time = time * 60 + part;
    }
    return std::isfinite(time) && time <= player.duration ? time : -1;
}
QString Navigation::timestamp(double time, bool fractional) const {
    const auto whole = qint64(time);
    const auto tenths = qint64(time * 10) % 10;
    QString text = QString::number(whole / 60);
    if (whole >= 3600) text = QString("%1:%2").arg(whole / 3600).arg(whole / 60 % 60, 2, 10, QChar('0'));
    text += QString(":%1").arg(whole % 60, 2, 10, QChar('0'));
    if (fractional && tenths) text += "." + QString::number(tenths);
    return text;
}
QString Navigation::bookmarkClock(double time) const {
    for (const auto &item : std::as_const(player.record.bookmarks))
        if (time != when(item) && std::floor(when(item)) == std::floor(time))
            return timestamp(time) + "." + QString::number(qint64(time * 10) % 10);
    return timestamp(time);
}
double Navigation::current() const {
    double time = 0;
    if (player.seekInProgress() || mpv_get_property(player.handle(), "time-pos", MPV_FORMAT_DOUBLE, &time) < 0)
        return player.position;
    return qBound(0., time, player.duration);
}
QString Navigation::automaticLabel(double time) const {
    // mpv exposes the active cue only. Don't attach the playhead's text to another time.
    if (std::abs(current() - time) < tolerance) {
        char *cue = mpv_get_property_string(player.handle(), "sub-text");
        const auto line = clean(QString::fromUtf8(cue));
        mpv_free(cue);
        if (!line.isEmpty()) return line;
    }
    const auto name = chapterTitle(time);
    static const QRegularExpression generated("^Chapter [0-9]+$");
    return generated.match(name).hasMatch() ? QString{} : clean(name);
}
void Navigation::commit() {
    sortByTime(player.record.bookmarks);
    player.save();
    emit bookmarksChanged();
}
void Navigation::feedback(const QString &message, const QString &label, double progress) {
    emit player.indicatorRequested("bookmark", label.isEmpty() ? message : message + " · " + label, progress);
}
void Navigation::markCurrent() { if (player.loaded) mark(current(), {}); }
bool Navigation::mark(double time, QString label, int editing) {
    if (!player.loaded || player.duration <= 0 || !std::isfinite(time) || time < 0 || time > player.duration) return false;
    auto &items = player.record.bookmarks;
    if (editing >= items.size()) return false;
    label = clean(label);
    const int found = duplicate(items, time, editing);
    if (found >= 0) {
        if (editing >= 0) return false;
        const double existing = when(items[found]);
        const bool rename = !label.isEmpty() && label != title(items[found]);
        if (rename) {
            items[found] = QVariantMap{{"time", existing}, {"label", label}};
            commit();
        }
        feedback((rename ? tr("Renamed bookmark %1") : tr("Already bookmarked at %1")).arg(bookmarkClock(existing)),
                 title(items[found]));
        return true;
    }
    if (editing >= 0) items.removeAt(editing);
    else if (label.isEmpty()) label = automaticLabel(time);
    items.append(QVariantMap{{"time", time}, {"label", label}});
    commit();
    feedback((editing >= 0 ? tr("Bookmark %1") : tr("Bookmarked %1")).arg(bookmarkClock(time)), label);
    return true;
}
void Navigation::remove(int index) {
    if (!player.loaded) return;
    auto &items = player.record.bookmarks;
    if (index < 0) {
        const double now = current();
        double distance = 3;
        for (int i = 0; i < items.size(); ++i) {
            const double delta = std::abs(when(items[i]) - now);
            if (delta <= distance && (index < 0 || delta < distance)) { index = i; distance = delta; }
        }
    }
    if (index < 0 || index >= items.size()) return feedback(items.isEmpty() ? tr("No bookmarks") : tr("No bookmark here"));
    const auto clock = bookmarkClock(when(items[index]));
    removed = {items.takeAt(index)};
    commit();
    feedback(tr("Removed bookmark %1").arg(clock), title(removed.first()));
}
void Navigation::removeAll() {
    if (!player.loaded || player.record.bookmarks.isEmpty()) return;
    removed = player.record.bookmarks;
    player.record.bookmarks.clear();
    commit();
    feedback(removed.size() == 1 ? tr("Removed 1 bookmark") : tr("Removed %1 bookmarks").arg(removed.size()));
}
void Navigation::restore() {
    if (!player.loaded || removed.isEmpty()) return;
    auto &items = player.record.bookmarks;
    const auto count = items.size();
    for (const auto &mark : std::as_const(removed))
        if (duplicate(items, when(mark)) < 0) items.append(mark);
    removed.clear();
    commit();
    const auto restored = items.size() - count;
    feedback(restored == 1 ? tr("Restored 1 bookmark") : tr("Restored %1 bookmarks").arg(restored));
}
void Navigation::visit(int index) {
    const auto &items = player.record.bookmarks;
    if (!player.loaded || index < 0 || index >= items.size() || player.duration <= 0) return;
    const double time = when(items[index]);
    player.seekTo(time, time >= player.position, false);
    visited = time;
    player.save();
    feedback(tr("Bookmark %1").arg(bookmarkClock(time)), title(items[index]), time / player.duration);
}
void Navigation::bookmark(int direction) {
    if (!player.loaded) return;
    const auto &items = player.record.bookmarks;
    const double now = current();
    if (items.isEmpty()) return feedback(tr("No bookmarks"));
    if (direction > 0) {
        for (int i = 0; i < items.size(); ++i) if (when(items[i]) > now + tolerance) return visit(i);
        return feedback(tr("No next bookmark"));
    }
    for (int i = int(items.size()) - 1; i >= 0; --i) {
        const double time = when(items[i]);
        if (time < now - tolerance && !(std::abs(time - visited) < tolerance && now - visited < 3)) return visit(i);
    }
    feedback(tr("No previous bookmark"));
}
