#ifndef EP_CLIPBOARD_H
#define EP_CLIPBOARD_H
/* Text for other programs, and from them, where the system has a clipboard: only on Windows. EP's own clipping (edit.h) keeps
 * looks, footnotes and bookmarks; this is only the plain text of it. */
#include "edit.h"

/* Gives the system the text of a stretch that edit_copy() has just copied. Hidden text goes along only if it is shown.
   0 if the system wouldn't take it. */
int clipboard_give(const Document *document, uint32_t from, uint32_t to);
/* 1 if there is something to paste, from here or from another program. */
int clipboard_can_paste(void);
/* Puts what was cut or copied last, here or elsewhere, in the place of the selection. One undo step. Text from elsewhere gets the
   looks of the text around it. `*remark` gets a sentence for the user if not all went well, else NULL. Returns an EDIT_ result. */
int clipboard_paste(Editor *editor, uint32_t *cursor, uint32_t from, uint32_t to, const char **remark);
#endif
