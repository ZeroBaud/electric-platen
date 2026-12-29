#ifndef EP_PAGES_H
#define EP_PAGES_H
/* Works out on which page each row of a document stands, by the C++ version's rules: a page is full after its section's
 * number of rows, breaks end it early, and paragraphs that must stay together move to the next one. All rows from the
 * start would have to be counted for that, so a list of limited length keeps what the count was at some lines, and the
 * rest is counted a little at a time while the user isn't typing. */
#include "lines.h"

/* What the count is just before a line. */
typedef struct {
    uint32_t place;      /* Where the line starts. */
    uint16_t page, used; /* The page reached until there, from 1, and how many of its rows are used. */
} PagePoint;

typedef struct {
    LineBreaker breaker, look_ahead; /* The second is for paragraphs that must stay together. */
    uint32_t length;                 /* Of the text these numbers are for. */
    size_t link_count;
    unsigned section_ends;
    /* Known points come first in the list. After a gap follow old ones from before an edit, their places moved along:
       if the count meets one of them again, all the rest is still right too. */
    PagePoint *points;
    size_t room, known, old;         /* The old points are from `old` up to `room`. */
    unsigned spacing, lines_since;   /* Lines between the points, and since the last. */
    PagePoint reached;               /* Up to here everything is counted, */
    int is_settled;                  /* or if this is 1, up to the end. */
    PagePoint old_reached;           /* The same for the old points. */
    int old_is_settled;
    PagePoint asked;                 /* The point asked for last, usually the first visible line. */
    unsigned total;                  /* The last known number of pages, or 0. */
    /* Page numbers in the text: where the pages 10, 100, 1000 and 10000 start, or 0xFFFFFFFF. Behind the count these
       places are what they were before the last edits, until the count gets there. */
    uint32_t long_pages[LONG_PAGES];
    int has_fields;                  /* 1 if there are such numbers. */
    int is_unsure;                   /* 1 if the places weren't kept right, since there were none. */
    int has_moved;                   /* Set to 1 if lines with page numbers may break elsewhere now. */
    uint32_t typed_at, typed_start;  /* Where a letter was typed last, and where its paragraph starts. */
    int has_typed;                   /* 1 if that is known: the next letter mostly follows. */
    int (*must_stop)(void);          /* While pages_count() runs: 1 if a key waits, or NULL to ask nobody. */
    int was_stopped;                 /* 1 if it said so while looking ahead: that line is counted again later. */
} Pages;

void pages_begin(Pages *pages, const Document *document); /* Forgets everything. The first time, all must be 0. */
void pages_free(Pages *pages);
/* After an edit: `from` is where the text may differ, and the last `behind` bytes are the same as before. `is_typing`
   says that only letters inside one paragraph came or went. */
void pages_edited(Pages *pages, uint32_t from, uint32_t behind, int is_typing);
void pages_count(Pages *pages, int lines); /* Goes on counting, until `must_stop` says so. */

/* Finds the count before a row of a line. Returns 0 if so much must be counted first that it would take too long. */
int pages_find(Pages *pages, const TextLine *line, int part, PagePoint *point);
/* Moves the count on to a row. Returns 1 if a new page begins above it because the last one is full. */
int pages_enter_row(Pages *pages, const TextLine *line, int part, PagePoint *point);
void pages_leave_row(Pages *pages, const TextLine *line, int part, PagePoint *point); /* Moves it behind the row. */
#endif
