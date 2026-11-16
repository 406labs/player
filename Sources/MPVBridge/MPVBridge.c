#include "MPVBridge.h"
#include <dlfcn.h>
#include <OpenGL/gl3.h>

static void *get_proc(void *ctx, const char *name) {
    return dlsym(RTLD_DEFAULT, name);
}

mpv_render_context *player_create_renderer(mpv_handle *handle, int *error) {
    mpv_opengl_init_params gl = { .get_proc_address = get_proc };
    mpv_render_param params[] = {
        { MPV_RENDER_PARAM_API_TYPE, MPV_RENDER_API_TYPE_OPENGL },
        { MPV_RENDER_PARAM_OPENGL_INIT_PARAMS, &gl },
        { MPV_RENDER_PARAM_INVALID, NULL }
    };
    mpv_render_context *result = NULL;
    *error = mpv_render_context_create(&result, handle, params);
    return result;
}

void player_render(mpv_render_context *context, int width, int height) {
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

int player_frame_has_content(int width, int height) {
    unsigned char pixel[4];
    for (int x = 1; x <= 3; x++) {
        glReadPixels(width * x / 4, height / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
        if (pixel[0] > 20 || pixel[1] > 20 || pixel[2] > 20) return 1;
    }
    return 0;
}
