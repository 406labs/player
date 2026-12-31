#pragma once
// mpv's functions that wait for its answer. Everything that can run in the window's thread uses these.
#include "PictureWait.h"
#include <mpv/client.h>

inline int mpvGet(mpv_handle *mpv, const char *name, mpv_format format, void *data) {
    return PictureWait::during([=] { return mpv_get_property(mpv, name, format, data); });
}
inline char *mpvGetString(mpv_handle *mpv, const char *name) {
    return PictureWait::during([=] { return mpv_get_property_string(mpv, name); });
}
inline int mpvSet(mpv_handle *mpv, const char *name, mpv_format format, void *data) {
    return PictureWait::during([=] { return mpv_set_property(mpv, name, format, data); });
}
inline int mpvSetString(mpv_handle *mpv, const char *name, const char *value) {
    return PictureWait::during([=] { return mpv_set_property_string(mpv, name, value); });
}
inline int mpvCommand(mpv_handle *mpv, const char **args, mpv_node *result = nullptr) {
    return PictureWait::during([=] { return mpv_command_ret(mpv, args, result); });
}
inline mpv_event *mpvWaitEvent(mpv_handle *mpv, double seconds) {
    return PictureWait::during([=] { return mpv_wait_event(mpv, seconds); });
}
