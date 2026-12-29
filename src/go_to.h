#ifndef EP_GO_TO_H
#define EP_GO_TO_H
/* Temporary state shared by the command overlay and the page-work overlay beside it. */
#include "box.h"
#include "insert.h"
#include "window_parts.h"

enum { GO_PAGE, GO_SECTION, GO_FOOTNOTE, GO_ANNOTATION, GO_BOOKMARK };

typedef struct {
    Window *window;               /* The document and its existing page counts. */
    BoxField fields[2];           /* Kind and number, or the bookmark names. */
    BoxExtras extras;             /* Public callbacks survive a change of DOS overlay. */
    Bookmark *bookmarks;          /* The same ordered ranges used by Insert > Bookmark. */
    char **names;                 /* One allocation holds pointers followed by their names. */
    int bookmark_count, kind;     /* List length and the currently displayed kind. */
    char range[48];               /* A cheap known limit; never starts pagination for the box. */
    uint32_t wanted, place;       /* Requested number and the destination, committed only on success. */
    uint32_t layout_top;          /* First body row of a Layout page. */
    LineBreaker breaker;          /* Replay a bounded Draft checkpoint without a large stack frame. */
    TextReader reader;            /* Read note marks from disk, never the whole document. */
} GoToDraft;

/* Find a destination: 1 for success, 0 if missing, -1 if Esc stopped the work. */
int go_to_destination(GoToDraft *draft);
#endif
