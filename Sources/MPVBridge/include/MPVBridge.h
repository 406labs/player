#include <mpv/client.h>
#include <mpv/render_gl.h>
/// Resolves an OpenGL function; NULL means look it up in the process (macOS).
typedef void *(*player_proc_resolver)(const char *name);
mpv_render_context *player_create_renderer(mpv_handle *handle, int *error);
/// Linux passes the GL loader and the Wayland or X11 display GTK is using.
mpv_render_context *player_create_renderer_for_display(mpv_handle *handle, int *error, player_proc_resolver procs,
                                                       void *wayland_display, void *x11_display);
void player_render(mpv_render_context *context, int width, int height);
int player_frame_has_content(int width, int height);
/// Percentage (0-100) of sampled pixels in the middle of the bound framebuffer that are nearly black.
int player_frame_dark_percent(int width, int height);
typedef struct player_render_stats {
    uint64_t renders, new_frames, redraws, repeats, empty_frames, draw_calls, timer_queries;
} player_render_stats;
player_render_stats player_get_render_stats(void);
