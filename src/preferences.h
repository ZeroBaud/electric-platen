#ifndef EP_PREFERENCES_H
#define EP_PREFERENCES_H
#include "dialog.h"
/* Returns a save failure message, or NULL; Cancel leaves view choices alone. */
const char *preferences_box(const Backdrop *backdrop);
const char *colors_box(const Backdrop *backdrop);
#endif
