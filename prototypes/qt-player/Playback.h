#pragma once
#include <QObject>
#include <QProcess>
#include <QQuickImageProvider>
#include <QMutex>
#include <QTimer>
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
public:
    explicit Playback(PreviewImages *images);
    ~Playback() override;
    mpv_handle *handle() const { return client.get(); }
    void rendererReady();
    void fail(QString message);
    void open(const QString &path);
    void save();
    Q_INVOKABLE void chooseFile();
    Q_INVOKABLE void chooseSubtitles();
    Q_INVOKABLE void addSubtitles(const QString &path);
    Q_INVOKABLE void toggleSubtitles();
    Q_INVOKABLE void togglePause();
    Q_INVOKABLE void seek(double seconds);
    Q_INVOKABLE void requestPreview(double seconds);
    Q_INVOKABLE void clearPreview();
    QString title, error, preview;
    double position = 0, duration = 0;
    bool paused = false, subtitles = true;
signals:
    void changed();
    void previewChanged();
    void frameRequested();
private:
    void drain();
    void load();
    void startPreview();
    void command(const QStringList &arguments);
    std::unique_ptr<mpv_handle, decltype(&mpv_terminate_destroy)> client{nullptr, mpv_terminate_destroy};
    PreviewImages *images;
    QString file, resumeKey;
    bool ready = false, loaded = false;
    QTimer debounce;
    QProcess decoder;
    qint64 desiredSecond = -1, decodingSecond = -1;
    QString decodingFile;
    unsigned revision = 0;
};
