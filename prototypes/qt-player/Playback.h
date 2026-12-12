#pragma once
#include <QObject>
#include <QProcess>
#include <QQuickImageProvider>
#include <QMutex>
#include <QCache>
#include <QVariant>
#include <QUrl>
#include <mpv/client.h>
#include <memory>

class PreviewImages : public QQuickImageProvider {
public:
    PreviewImages() : QQuickImageProvider(Image) {}
    void set(QImage image);
    QImage requestImage(const QString &, QSize *size, const QSize &) override;
private:
    QMutex mutex;
    QImage current;
};

class Playback : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString title MEMBER title NOTIFY changed)
    Q_PROPERTY(QString error MEMBER error NOTIFY changed)
    Q_PROPERTY(double position MEMBER position NOTIFY changed)
    Q_PROPERTY(double duration MEMBER duration NOTIFY changed)
    Q_PROPERTY(bool paused MEMBER paused NOTIFY changed)
    Q_PROPERTY(bool subtitles MEMBER subtitles NOTIFY changed)
    Q_PROPERTY(QString preview MEMBER preview NOTIFY previewChanged)
    Q_PROPERTY(qint64 previewSecond MEMBER previewSecond NOTIFY previewChanged)
    Q_PROPERTY(QStringList episodes MEMBER episodes NOTIFY folderChanged)
    Q_PROPERTY(int episode MEMBER episode NOTIFY folderChanged)
    Q_PROPERTY(QVariantList audioTracks MEMBER audioTracks NOTIFY tracksChanged)
    Q_PROPERTY(QVariantList subtitleTracks MEMBER subtitleTracks NOTIFY tracksChanged)
    Q_PROPERTY(int volume READ volume WRITE setVolume NOTIFY volumeChanged)
    Q_PROPERTY(double audioDelay MEMBER audioDelay NOTIFY changed)
    Q_PROPERTY(double subtitleDelay MEMBER subtitleDelay NOTIFY changed)
public:
    Playback(PreviewImages *images, bool headless);
    ~Playback() override;
    mpv_handle *handle() const { return client.get(); }
    void rendererReady();
    void fail(QString message);
    void open(const QString &path);
    void save();
    Q_INVOKABLE void chooseFile();
    Q_INVOKABLE void openDroppedFile(const QUrl &url);
    Q_INVOKABLE void openEpisode(int index);
    Q_INVOKABLE void stepEpisode(int direction);
    Q_INVOKABLE void cycleTrack(bool audio);
    Q_INVOKABLE void chooseTrack(bool audio, int id);
    Q_INVOKABLE void setDelay(bool audio, double seconds);
    int volume() const { return level; }
    void setVolume(int value);
    Q_INVOKABLE void toggleMute() { setVolume(level ? 0 : unmuted); }
    Q_INVOKABLE void chooseSubtitles();
    Q_INVOKABLE void addSubtitles(const QString &path);
    Q_INVOKABLE void toggleSubtitles();
    Q_INVOKABLE void togglePause();
    Q_INVOKABLE void seek(double seconds);
    Q_INVOKABLE void skip(double seconds);
    Q_INVOKABLE void requestPreview(double seconds);
    Q_INVOKABLE void clearPreview();
    QString title, error, preview;
    qint64 previewSecond = -1;
    QStringList episodes;
    int episode = -1;
    QVariantList audioTracks, subtitleTracks;
    double audioDelay = 0, subtitleDelay = 0;
    double position = 0, duration = 0;
    bool paused = false, subtitles = true;
signals:
    void changed();
    void previewChanged();
    void frameRequested();
    void folderChanged();
    void tracksChanged();
    void volumeChanged();
    // Only explicit actions request feedback. Engine observations and initial loading stay silent.
    void indicatorRequested(QString symbol, QString text, double progress);
    void seekRequested(double target, bool forward);
    void mediaChanging();
private:
    void seekTo(double seconds, bool forward);
    void scanFolder();
    void readTracks(const mpv_node &tracks);
    int level = 80, unmuted = 80;
    void drain();
    void load();
    void startPreview();
    void showPreview(qint64 second, const QImage &image);
    void command(const QStringList &arguments);
    std::unique_ptr<mpv_handle, decltype(&mpv_terminate_destroy)> client{nullptr, mpv_terminate_destroy};
    PreviewImages *images;
    QString file, resumeKey;
    bool ready = false, loaded = false;
    QCache<qint64, QImage> thumbnails{48};
    QProcess decoder;
    qint64 desiredSecond = -1, decodingSecond = -1;
    QString decodingFile;
    unsigned revision = 0;
};
