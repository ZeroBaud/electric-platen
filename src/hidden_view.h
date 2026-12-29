#ifndef EP_HIDDEN_VIEW_H
#define EP_HIDDEN_VIEW_H
#include "window_parts.h"
void hidden_preferences(Window *window);
void hidden_progress_begin(Window *window);
int hidden_show_progress(uint32_t place);
void hidden_finish_cancel(Window *window);
void hidden_follow_cursor(Window *window);
int hidden_move_cursor(Window *window, uint32_t key);
void hidden_format_notice(Window *window, uint32_t from, uint32_t until);
#endif
