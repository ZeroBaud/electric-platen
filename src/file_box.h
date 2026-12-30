#ifndef EP_FILE_BOX_H
#define EP_FILE_BOX_H
/* The boxes that find a file: Open, Save As, Attach Style Sheet, Save Styles As, Insert File, Insert Picture, Save as PDF and Print. */
#include "dialog.h"
enum { PATH_ROOM = 260 };
enum { BOX_OPEN, BOX_SAVE_AS, BOX_ATTACH_STYLES, BOX_SAVE_STYLES, BOX_INSERT_FILE, BOX_INSERT_PICTURE, BOX_SAVE_PDF, BOX_PRINT_FILE };
/* Lets the user find and name a file. `path` holds the document's present name or is empty, and gets the full path of the
   chosen file. `*is_text` is for Save As only, both ways: plain text or Word. Returns 0 if the user left. */
int file_box(const Backdrop *backdrop, int kind, char path[PATH_ROOM], int *is_text);
#endif
