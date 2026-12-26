#ifndef EP_PREFERENCES_H
#define EP_PREFERENCES_H
#include "dialog.h"
/* Returns a save failure message, or NULL; Cancel leaves view choices alone. */
const char *preferences_box(const Backdrop *backdrop);
const char *colors_box(const Backdrop *backdrop);
/* The box behind "Preview Screen...". Returns what to tell the user, or NULL. */
const char *preview_options_box(const Backdrop *backdrop);
int preview_is_quick(void); /* 1 if speed counts more than fine letters and pictures. */
#endif
