#pragma once

#include <QObject>
#include <QVariantList>

class Playback;

class Navigation final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList chapters MEMBER chapters NOTIFY chaptersChanged)
    Q_PROPERTY(QVariantList bookmarks READ bookmarks NOTIFY bookmarksChanged)
    Q_PROPERTY(int removedCount READ removedCount NOTIFY bookmarksChanged)
public:
    explicit Navigation(Playback &player);
    const QVariantList &chapterList() const { return chapters; }
    QVariantList bookmarks() const;
    int removedCount() const { return removed.size(); }
    Q_INVOKABLE QString chapterTitle(double time) const;
    Q_INVOKABLE int chapterAt(double time) const;
    Q_INVOKABLE void chapter(int direction);
    Q_INVOKABLE void frame(int direction);
    Q_INVOKABLE void jump(double time);
    Q_INVOKABLE double parseTime(const QString &text) const;
    Q_INVOKABLE QString timestamp(double time, bool fractional = false) const;
    Q_INVOKABLE QString bookmarkClock(double time) const;
    Q_INVOKABLE void markCurrent();
    Q_INVOKABLE bool mark(double time, QString label, int editing = -1);
    Q_INVOKABLE void remove(int index = -1);
    Q_INVOKABLE void removeAll();
    Q_INVOKABLE void restore();
    Q_INVOKABLE void visit(int index);
    Q_INVOKABLE void bookmark(int direction);
signals:
    void chaptersChanged();
    void bookmarksChanged();
private:
    void load();
    void commit();
    void feedback(const QString &message, const QString &label = {}, double progress = -1);
    QString automaticLabel(double time) const;
    double current() const;
    Playback &player;
    QVariantList chapters, removed;
    bool ready = false;
    double visited = -1;
};
