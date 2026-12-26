#pragma once

#include <QObject>
#include <QQuickImageProvider>
#include <QVariant>
#include <memory>

class QNetworkAccessManager;

// Decodes downloaded pictures just large enough to cover the size they are shown at. Qt's own
// loader would also enlarge the ones that are smaller than that.
class TVmazeImages final : public QQuickImageProvider {
public:
    explicit TVmazeImages(const QString &directory) : QQuickImageProvider(Image), directory(directory) {}
    QImage requestImage(const QString &id, QSize *size, const QSize &requested) override;
private:
    const QString directory;
};

class TVmaze final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap options READ options NOTIFY settingsChanged)
    Q_PROPERTY(bool enabled READ enabled NOTIFY settingsChanged)
    Q_PROPERTY(bool needsProgress READ needsProgress NOTIFY settingsChanged)
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    Q_PROPERTY(QString cacheSize READ cacheSize NOTIFY cacheChanged)
    Q_PROPERTY(QVariantList results READ results NOTIFY searchChanged)
    Q_PROPERTY(bool searching READ searching NOTIFY searchChanged)
    Q_PROPERTY(QString searchError READ searchError NOTIFY searchChanged)
public:
    explicit TVmaze(QString cacheDirectory = {}, QNetworkAccessManager *transport = nullptr);
    ~TVmaze() override;
    QString cacheDirectory() const;
    QVariantMap options() const;
    bool enabled() const;
    bool needsProgress() const;
    int revision() const;
    QString cacheSize() const;
    QVariantList results() const;
    bool searching() const;
    QString searchError() const;

    static QVariantMap parse(const QString &path);
    Q_INVOKABLE QString suggestedTitle(const QString &path) const;
    Q_INVOKABLE void setOption(const QString &key, bool value);
    Q_INVOKABLE void disable();
    Q_INVOKABLE void clearCache(bool resetMatches);
    Q_INVOKABLE void search(const QString &query);
    Q_INVOKABLE void selection(const QString &path, int id);
    Q_INVOKABLE void request(const QString &path);
    Q_INVOKABLE QVariantMap metadata(const QString &path, const QStringList &files, const QStringList &finished) const;
    Q_INVOKABLE void prepareOrder(const QString &path);
    Q_INVOKABLE int adjacent(const QString &path, const QStringList &files, int direction) const;
    // How many of the files come after this one, in episode order when that is on.
    int later(const QString &path, const QStringList &files) const;
    Q_INVOKABLE void prepareHints(const QString &path);
    Q_INVOKABLE QVariantMap hints(const QString &path) const;
signals:
    void changed();
    void searchChanged();
    void settingsChanged();
    void cacheChanged();
private:
    struct State;
    std::unique_ptr<State> state;
};
