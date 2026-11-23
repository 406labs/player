#include <mpv/client.h>
#include <mpv/render_gl.h>
mpv_render_context *player_create_renderer(mpv_handle *handle, int *error);
void player_render(mpv_render_context *context, int width, int height);
int player_frame_has_content(int width, int height);
typedef struct player_render_stats {
    uint64_t renders, new_frames, redraws, repeats, empty_frames, draw_calls, timer_queries;
} player_render_stats;
player_render_stats player_get_render_stats(void);
