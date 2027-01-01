#ifndef EP_QUEUE_PRINT_H
#define EP_QUEUE_PRINT_H
/* What File > Print needs to know about the printers of Linux and Windows. On DOS there are none, and all this takes no room in the program. */
#ifdef __WATCOMC__
#define queue_places(last) NULL
#define queue_places_free() ((void)0)
#define queue_find(name) (-1)
#define queue_wants_bytes(name) NULL
#define queue_file_begin(path, room) 0
#define queue_file_end(path) ((void)0)
#define queue_send_bytes(name, path, copies) NULL
#define queue_use_fonts(before) NULL
#define queue_print_pages(window, pages, wishes, name, path, copies, problem) TEXT_NOT_WRITTEN
#else
#include "queue.h"
#include "text_pages.h"
#include "window_parts.h"

/* A list for a box: the printers, the usual one first, then `last` and NULL. Returns NULL if there are no printers. It asks the system anew. */
const char *const *queue_places(const char *last);
void queue_places_free(void);
int queue_find(const char *name);            /* 1 or more if the list has a printer of that name, or -1. */
/* Takes the fonts of today's printers, which are those of a PDF file, and loads their widths. `before` is the present printer's file.
   Returns what is wrong, or NULL; the caller brings the printer before back in any case. */
const char *queue_use_fonts(const char *before);
/* Prints the wanted pages with fonts, lines and pictures, by way of the file `path` if the system needs one. Returns a TEXT_ result; `*problem` is
   what went wrong with the printer, or NULL. Nothing is sent if there is no such page. */
int queue_print_pages(Window *window, PrintPages *pages, const TextWishes *wishes, const char *name, const char *path, unsigned copies,
                      const char **problem);
#endif
#endif
