#include <mpv/client.h>
#include <mpv/render_gl.h>
mpv_render_context *player_create_renderer(mpv_handle *handle, int *error);
void player_render(mpv_render_context *context, int width, int height);
int player_frame_has_content(int width, int height);
