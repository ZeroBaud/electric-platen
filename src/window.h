#ifndef EP_WINDOW_H
#define EP_WINDOW_H
#include "edit.h"
/* Shows the document for typing until the user leaves with Ctrl+Q. The screen is open already.
   `path` is where Ctrl+S saves, `message` the first one in the bottom line, or NULL. */
void window_run(Editor *editor, const char *path, const char *message);
#endif
