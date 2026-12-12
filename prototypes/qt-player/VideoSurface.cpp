#include "Playback.h"
#include "VideoSurface.h"
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QOpenGLFunctions>
#include <QQuickOpenGLUtils>
#include <mpv/render_gl.h>

namespace {
class VideoRenderer final : public QQuickFramebufferObject::Renderer {
public:
    explicit VideoRenderer(Playback *player) : player(player) {}
    ~VideoRenderer() override {
        if (context) {
            mpv_render_context_set_update_callback(context, nullptr, nullptr);
            mpv_render_context_free(context);
        }
    }
    void render() override {
        QQuickOpenGLUtils::resetOpenGLState();
        if (!attempted) initialize();
        auto *fbo = framebufferObject();
        if (context) mpv_render_context_update(context);
        if (context && softwareSurface) {
            renderSoftwareFrame(fbo);
        } else if (context) {
            mpv_opengl_fbo target{int(fbo->handle()), fbo->width(), fbo->height(), 0};
            int block = 0;
            mpv_render_param params[] = {{MPV_RENDER_PARAM_OPENGL_FBO, &target},
                {MPV_RENDER_PARAM_BLOCK_FOR_TARGET_TIME, &block}, {MPV_RENDER_PARAM_INVALID, nullptr}};
            mpv_render_context_render(context, params);
        } else {
            auto *gl = QOpenGLContext::currentContext()->functions();
            gl->glClearColor(0, 0, 0, 1);
            gl->glClear(GL_COLOR_BUFFER_BIT);
        }
        QQuickOpenGLUtils::resetOpenGLState();
    }
private:
    void renderSoftwareFrame(QOpenGLFramebufferObject *fbo) {
        // On software GL the frame already lives in CPU memory. Upload it to
        // the same Quick texture instead of running mpv's shaders in llvmpipe.
        if (pixels.size() != fbo->size()) pixels = QImage(fbo->size(), QImage::Format_RGB888);
        int size[] = {pixels.width(), pixels.height()};
        size_t stride = size_t(pixels.bytesPerLine());
        mpv_render_param params[] = {{MPV_RENDER_PARAM_SW_SIZE, size},
            {MPV_RENDER_PARAM_SW_FORMAT, const_cast<char *>("rgb24")},
            {MPV_RENDER_PARAM_SW_STRIDE, &stride}, {MPV_RENDER_PARAM_SW_POINTER, pixels.bits()},
            {MPV_RENDER_PARAM_INVALID, nullptr}};
        mpv_render_context_render(context, params);
        auto *gl = QOpenGLContext::currentContext()->functions();
        gl->glBindTexture(GL_TEXTURE_2D, fbo->texture());
        gl->glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        gl->glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, size[0], size[1], GL_RGB,
                            GL_UNSIGNED_BYTE, pixels.constBits());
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
#if defined(Q_OS_LINUX) || defined(Q_OS_WIN)
        const auto *name = QOpenGLContext::currentContext()->functions()->glGetString(GL_RENDERER);
        const QByteArray renderer(reinterpret_cast<const char *>(name));
        softwareSurface = renderer.startsWith("llvmpipe") || renderer == "softpipe";
        if (softwareSurface || renderer.startsWith("virgl")) {
            // These virtual and software renderers do not supply a video decoder.
            // Configure before context creation, which otherwise probes interop drivers.
            mpv_set_option_string(player->handle(), "gpu-hwdec-interop", "no");
            mpv_set_option_string(player->handle(), "hwdec", "no");
            qInfo("Using software video decoding on %s", renderer.constData());
        }
#endif
        if (softwareSurface) {
            params[0].data = const_cast<char *>(MPV_RENDER_API_TYPE_SW);
            params[1] = {MPV_RENDER_PARAM_INVALID, nullptr};
        }
        int result = mpv_render_context_create(&context, player->handle(), params);
        if (result < 0) {
            QMetaObject::invokeMethod(player, [p = player, result] { p->fail(mpv_error_string(result)); }, Qt::QueuedConnection);
            return;
        }
        mpv_render_context_set_update_callback(context, [](void *ctx) {
            auto *p = static_cast<Playback *>(ctx);
            QMetaObject::invokeMethod(p, &Playback::frameRequested, Qt::QueuedConnection);
        }, player);
        QMetaObject::invokeMethod(player, &Playback::rendererReady, Qt::QueuedConnection);
    }
    Playback *player;
    mpv_render_context *context = nullptr;
    bool attempted = false, softwareSurface = false;
    QImage pixels;
};
}
VideoSurface::VideoSurface() {
    // mpv's default orientation starts at the texture's top row.
    setMirrorVertically(false);
}
void VideoSurface::setPlayer(Playback *value) {
    if (playback == value) return;
    if (playback) disconnect(playback, nullptr, this, nullptr);
    playback = value;
    if (playback) connect(playback, &Playback::frameRequested, this, &QQuickItem::update);
}
QQuickFramebufferObject::Renderer *VideoSurface::createRenderer() const {
    return new VideoRenderer(playback);
}
