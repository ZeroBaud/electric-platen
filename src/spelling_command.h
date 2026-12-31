#ifndef EP_SPELLING_COMMAND_H
#define EP_SPELLING_COMMAND_H
/* Utilities > Spelling, with no session memory kept after the command. */
#include "window_parts.h"

void spelling_command(Window *window);
int spelling_available(void); /* Looks for the list when a menu opens, never while typing. */
#endif
