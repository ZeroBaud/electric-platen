#ifndef EP_PDF_FILE_H
#define EP_PDF_FILE_H
/* Writes printed pages to a PDF file, with the fonts that every PDF reader has built in. */
#include "print_pages.h"

typedef struct {
    const char *title;    /* Shown by the reader: the document's name. */
    void *context;
    /* Finds a linked picture. Returns 0 if there is none: its box with the name stays. May be NULL. */
    int (*find_picture)(void *context, const char *name, char *path, size_t room);
    /* Called before each page, counted from 1, and once more behind the last. Returns 1 to give up. May be NULL. */
    int (*begin_page)(unsigned page);
    /* Called at least once a line. Returns 1, from then on always, to give up. May be NULL. On DOS both must always be in memory. */
    int (*must_stop)(void);
} PdfWishes;
/* Returns what went wrong, or NULL; `*was_stopped` is 1 if the user gave up. A file of that name is only replaced once the new
   one is complete. */
const char *pdf_write(PrintPages *pages, const char *path, const PdfWishes *wishes, int *was_stopped);
/* Only for a page's list, when it fills the memory: writes what is on it so far. */
void pdf_play_early(void *context);
#endif
