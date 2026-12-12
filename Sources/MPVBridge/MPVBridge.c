#include "MPVBridge.h"
#include <dlfcn.h>
#ifdef __APPLE__
#include <OpenGL/gl3.h>
#else
#include <epoxy/gl.h>
#endif
#include <stdlib.h>
#include <string.h>

// Opt-in diagnostics, confined to the main render thread. Count actual GL
// submissions separately from mpv frame requests and AppKit draw calls.
static int diagnostics;
static player_render_stats stats;
static void diagnostic_draw_arrays(GLenum mode, GLint first, GLsizei count) {
    stats.draw_calls++;
    glDrawArrays(mode, first, count);
}
static void diagnostic_begin_query(GLenum target, GLuint query) {
    if (target == GL_TIME_ELAPSED) stats.timer_queries++;
    glBeginQuery(target, query);
}
player_render_stats player_get_render_stats(void) { return stats; }

static player_proc_resolver resolver;
static void *get_proc(void *ctx, const char *name) {
    if (diagnostics && !strcmp(name, "glDrawArrays")) return diagnostic_draw_arrays;
    if (diagnostics && !strcmp(name, "glBeginQuery")) return diagnostic_begin_query;
    return resolver ? resolver(name) : dlsym(RTLD_DEFAULT, name);
}

mpv_render_context *player_create_renderer(mpv_handle *handle, int *error) {
    return player_create_renderer_for_display(handle, error, NULL, NULL, NULL);
}

mpv_render_context *player_create_renderer_for_display(mpv_handle *handle, int *error, player_proc_resolver procs,
                                                       void *wayland_display, void *x11_display) {
    diagnostics = getenv("PLAYER_RENDER_STATS") != NULL;
    resolver = procs;
    mpv_opengl_init_params gl = { .get_proc_address = get_proc };
    // mpv needs the window system's display to share it with hardware decoders.
    mpv_render_param params[4] = {
        { MPV_RENDER_PARAM_API_TYPE, MPV_RENDER_API_TYPE_OPENGL },
        { MPV_RENDER_PARAM_OPENGL_INIT_PARAMS, &gl },
        { MPV_RENDER_PARAM_INVALID, NULL },
        { MPV_RENDER_PARAM_INVALID, NULL }
    };
    if (wayland_display) params[2] = (mpv_render_param){ MPV_RENDER_PARAM_WL_DISPLAY, wayland_display };
    else if (x11_display) params[2] = (mpv_render_param){ MPV_RENDER_PARAM_X11_DISPLAY, x11_display };
    mpv_render_context *result = NULL;
    *error = mpv_render_context_create(&result, handle, params);
    return result;
}

void player_render(mpv_render_context *context, int width, int height) {
    if (diagnostics) {
        mpv_render_frame_info info = {0};
        mpv_render_param param = {MPV_RENDER_PARAM_NEXT_FRAME_INFO, &info};
        mpv_render_context_get_info(context, param);
        stats.renders++;
        if (!(info.flags & MPV_RENDER_FRAME_INFO_PRESENT)) stats.empty_frames++;
        else if (info.flags & MPV_RENDER_FRAME_INFO_REDRAW) stats.redraws++;
        else if (info.flags & MPV_RENDER_FRAME_INFO_REPEAT) stats.repeats++;
        else stats.new_frames++;
    }
    GLint framebuffer = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &framebuffer);
    mpv_opengl_fbo fbo = { .fbo = framebuffer, .w = width, .h = height };
    int flip = 1;
    // AppKit renders on the UI thread. The core schedules frames with zero
    // video-timing-offset, so rendering must not wait for their target time.
    int block_for_target_time = 0;
    mpv_render_param params[] = {
        { MPV_RENDER_PARAM_OPENGL_FBO, &fbo },
        { MPV_RENDER_PARAM_FLIP_Y, &flip },
        { MPV_RENDER_PARAM_BLOCK_FOR_TARGET_TIME, &block_for_target_time },
        { MPV_RENDER_PARAM_INVALID, NULL }
    };
    mpv_render_context_render(context, params);
}

int player_frame_dark_percent(int width, int height) {
    // Only the middle of the frame: letterbox and pillarbox bars are black by design.
    int left = width / 4, bottom = height * 3 / 8, w = width / 2, h = height / 4;
    if (w <= 0 || h <= 0) return 0;
    unsigned char *pixels = malloc((size_t)w * h * 4);
    if (!pixels) return 0;
    glReadPixels(left, bottom, w, h, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    long dark = 0, total = 0;
    for (int y = 0; y < h; y += 3) {
        for (int x = 0; x < w; x += 3) {
            const unsigned char *p = pixels + ((size_t)y * w + x) * 4;
            if (p[0] < 40 && p[1] < 40 && p[2] < 40) dark++;
            total++;
        }
    }
    free(pixels);
    return total ? (int)(dark * 100 / total) : 0;
}

int player_frame_has_content(int width, int height) {
    unsigned char pixel[4];
    for (int x = 1; x <= 3; x++) {
        glReadPixels(width * x / 4, height / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
        if (pixel[0] > 20 || pixel[1] > 20 || pixel[2] > 20) return 1;
    }
    return 0;
}
