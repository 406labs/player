#include "Playback.h"
#include "PictureWait.h"
#include "VideoSurface.h"
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QOpenGLFunctions>
#include <QQuickOpenGLUtils>
#include <QQuickWindow>
#include <QRunnable>
#include <mpv/render_gl.h>

// Lives in the thread that draws, which can be the window's own.
struct VideoSurface::Pictures {
    mpv_render_context *context = nullptr;
    QOpenGLContext *graphics = nullptr;
    // mpv gave its latest picture without drawing it.
    bool taken = false;

    void take() {
        // The window can have closed or changed its graphics since.
        if (!context || QOpenGLContext::currentContext() != graphics) return;
        if (!(mpv_render_context_update(context) & MPV_RENDER_UPDATE_FRAME)) return;
        // mpv keeps it as the current picture, and draws it the next time. By now, the window's thread can have its answer. This is
        // still needed then, because its next question can already wait for this picture.
        int skip = 1, block = 0;
        mpv_render_param params[] = {{MPV_RENDER_PARAM_SKIP_RENDERING, &skip},
            {MPV_RENDER_PARAM_BLOCK_FOR_TARGET_TIME, &block}, {MPV_RENDER_PARAM_INVALID, nullptr}};
        mpv_render_context_render(context, params);
        QQuickOpenGLUtils::resetOpenGLState();
        taken = true;
    }
};

namespace {
class VideoRenderer final : public QQuickFramebufferObject::Renderer {
public:
    VideoRenderer(Playback *player, VideoSurface::Counters *counters, std::shared_ptr<VideoSurface::Pictures> pictures)
        : player(player), counters(counters), pictures(std::move(pictures)) {}
    ~VideoRenderer() override {
        if (context) {
            if (pictures->context == context) pictures->context = nullptr;
            mpv_render_context_set_update_callback(context, nullptr, nullptr);
            mpv_render_context_free(context);
        }
    }
    void synchronize(QQuickFramebufferObject *item) override {
        surface = static_cast<VideoSurface *>(item);
        hidden = player->pictureHidden;
        if (hasMedia == surface->hasMedia()) return;
        hasMedia = !hasMedia;
        if (!hasMedia) pixels = {};
        invalidateFramebufferObject();
    }
    QOpenGLFramebufferObject *createFramebufferObject(const QSize &size) override {
        // Qt always wants a framebuffer, and mpv needs somewhere to draw to keep its player moving.
        surface->framebuffer = hasMedia ? size : QSize(1, 1);
        return new QOpenGLFramebufferObject(surface->framebuffer);
    }
    void render() override {
        QQuickOpenGLUtils::resetOpenGLState();
        if (!attempted) initialize();
        auto *fbo = framebufferObject();
        if (context) mpv_render_context_update(context);
        const bool taken = std::exchange(pictures->taken, false);
        if (context && counters) {
            // Match the Swift MPVBridge definition of a new frame.
            mpv_render_frame_info info{};
            mpv_render_context_get_info(context, {MPV_RENDER_PARAM_NEXT_FRAME_INFO, &info});
            ++counters->renders;
            counters->size = fbo->size();
            if (taken || ((info.flags & MPV_RENDER_FRAME_INFO_PRESENT)
                && !(info.flags & (MPV_RENDER_FRAME_INFO_REPEAT | MPV_RENDER_FRAME_INFO_REDRAW))))
                ++counters->newFrames;
        }
        if (context && softwareSurface) {
            renderSoftwareFrame(fbo);
        } else if (context) {
            mpv_opengl_fbo target{int(fbo->handle()), fbo->width(), fbo->height(), 0};
            int block = 0;
            mpv_render_param params[] = {{MPV_RENDER_PARAM_OPENGL_FBO, &target},
                {MPV_RENDER_PARAM_BLOCK_FOR_TARGET_TIME, &block}, {MPV_RENDER_PARAM_INVALID, nullptr}};
            mpv_render_context_render(context, params);
        }
        // mpv may still have the closed file's last frame, which would fill the whole item with one color.
        // A hidden picture is drawn above all the same, since mpv waits for that.
        if (!context || !hasMedia || hidden) {
            fbo->bind();
            auto *gl = QOpenGLContext::currentContext()->functions();
            gl->glClearColor(0, 0, 0, 1);
            gl->glClear(GL_COLOR_BUFFER_BIT);
        }
        QQuickOpenGLUtils::resetOpenGLState();
    }
private:
    void renderSoftwareFrame(QOpenGLFramebufferObject *fbo) {
        // Upload the CPU-rendered frame to the existing Quick texture.
        // mpv requires a whole number of pixels per row. RGB888 QImages add
        // 4-byte padding, which can split a three-byte pixel during a resize.
        int size[] = {fbo->width(), fbo->height()};
        size_t stride = size_t(size[0]) * 3;
        pixels.resize(qsizetype(stride * size[1]));
        mpv_render_param params[] = {{MPV_RENDER_PARAM_SW_SIZE, size},
            {MPV_RENDER_PARAM_SW_FORMAT, const_cast<char *>("rgb24")},
            {MPV_RENDER_PARAM_SW_STRIDE, &stride}, {MPV_RENDER_PARAM_SW_POINTER, pixels.data()},
            {MPV_RENDER_PARAM_INVALID, nullptr}};
        const int result = mpv_render_context_render(context, params);
        auto *gl = QOpenGLContext::currentContext()->functions();
        if (result < 0) {
            gl->glClearColor(0, 0, 0, 1);
            gl->glClear(GL_COLOR_BUFFER_BIT);
            qWarning("Software video render failed: %s", mpv_error_string(result));
            return;
        }
        gl->glBindTexture(GL_TEXTURE_2D, fbo->texture());
        gl->glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        gl->glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, size[0], size[1], GL_RGB,
                            GL_UNSIGNED_BYTE, pixels.constData());
        gl->glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        gl->glBindTexture(GL_TEXTURE_2D, 0);
    }
    void initialize() {
        attempted = true;
        mpv_opengl_init_params gl{};
        gl.get_proc_address = [](void *, const char *name) -> void * {
            return reinterpret_cast<void *>(QOpenGLContext::currentContext()->getProcAddress(name));
        };
        mpv_render_param params[] = {{MPV_RENDER_PARAM_API_TYPE, const_cast<char *>(MPV_RENDER_API_TYPE_OPENGL)},
            {MPV_RENDER_PARAM_OPENGL_INIT_PARAMS, &gl}, {MPV_RENDER_PARAM_INVALID, nullptr}};
        const auto *name = QOpenGLContext::currentContext()->functions()->glGetString(GL_RENDERER);
        const QByteArray renderer(reinterpret_cast<const char *>(name));
        // With virgl, mpv's GL path can retain a sync_file descriptor per
        // presented frame until the render thread stalls. Keep Qt on GL.
        softwareSurface = renderer.startsWith("virgl") || renderer.toLower().contains("llvmpipe") || renderer == "softpipe"
            || qEnvironmentVariableIntValue("PLAYER_QT_SOFTWARE_VIDEO") == 1;
        // mpv's software ASS blitter assumes every glyph fits the current
        // frame. The RGBA blitter clips to the destination on resize. Reset
        // the option when a new GL context reuses the same mpv handle.
        const int osd = mpv_set_option_string(player->videoHandle(), "force-rgba-osd-rendering",
                                              softwareSurface ? "yes" : "no");
        if (osd < 0) qWarning("Cannot configure subtitle rendering: %s", mpv_error_string(osd));
        if (softwareSurface) {
            // These virtual and software renderers do not supply a video decoder.
            // Configure before context creation, which otherwise probes interop drivers.
            mpv_set_option_string(player->videoHandle(), "gpu-hwdec-interop", "no");
            mpv_set_option_string(player->videoHandle(), "hwdec", "no");
            qInfo("Using software video rendering on %s", renderer.constData());
            params[0].data = const_cast<char *>(MPV_RENDER_API_TYPE_SW);
            params[1] = {MPV_RENDER_PARAM_INVALID, nullptr};
        }
        int result = mpv_render_context_create(&context, player->videoHandle(), params);
        if (result < 0) {
            QMetaObject::invokeMethod(player, [p = player, result] { p->fail(mpv_error_string(result)); }, Qt::QueuedConnection);
            return;
        }
        *pictures = {context, QOpenGLContext::currentContext()};
        mpv_render_context_set_update_callback(context, [](void *ctx) {
            auto *p = static_cast<Playback *>(ctx);
            PictureWait::ready();
            QMetaObject::invokeMethod(p, &Playback::frameRequested, Qt::QueuedConnection);
        }, player);
        QMetaObject::invokeMethod(player, [p = player, software = softwareSurface] {
            p->rendererReady(software);
        }, Qt::QueuedConnection);
    }
    Playback *player;
    VideoSurface *surface = nullptr;
    VideoSurface::Counters *counters;
    const std::shared_ptr<VideoSurface::Pictures> pictures;
    bool hasMedia = false, hidden = false;
    mpv_render_context *context = nullptr;
    bool attempted = false, softwareSurface = false;
    QByteArray pixels;
};
}
VideoSurface::VideoSurface() : pictures(std::make_shared<Pictures>()) {
    // mpv's default orientation starts at the texture's top row.
    setMirrorVertically(false);
    setTextureFollowsItemSize(false);
}
void VideoSurface::setPlayer(Playback *value) {
    if (playback == value) return;
    if (playback) disconnect(playback, nullptr, this, nullptr);
    playback = value;
    if (playback) {
        connect(playback, &Playback::frameRequested, this, &QQuickItem::update);
        connect(playback, &Playback::changed, this, &VideoSurface::updateMedia);
        PictureWait::setTake([surface = QPointer(this)] {
            // Qt runs it in the thread that draws, at once if that's this one. It leaves it out while the window is hidden.
            if (surface && surface->window())
                surface->window()->scheduleRenderJob(QRunnable::create([pictures = surface->pictures] { pictures->take(); }), QQuickWindow::NoStage);
        });
    }
    updateMedia();
}
void VideoSurface::updateMedia() {
    const bool now = playback && !playback->path().isEmpty();
    if (media == now) return;
    media = now;
    setTextureFollowsItemSize(media);
    update();
}
QQuickFramebufferObject::Renderer *VideoSurface::createRenderer() const {
    return new VideoRenderer(playback, counters, pictures);
}
