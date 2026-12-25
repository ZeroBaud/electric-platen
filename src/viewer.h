#ifndef EP_VIEWER_H
#define EP_VIEWER_H
#include "document.h"
/* Shows a document and scrolls through it until Escape or Ctrl+Q. The screen is open already. */
void viewer_run(const Document *document, const char *name);
#endif
