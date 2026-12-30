#ifndef EP_TEXT_PAGES_H
#define EP_TEXT_PAGES_H
/* Writes printed pages as plain text, as the simplest printers take it: ten letters to an inch, six lines to an inch, each line ended by
   CR and LF and each page by a form feed. Shading and pictures are left out. The pages must be laid out without letter widths. */
#include "print_pages.h"

enum { TEXT_WRITTEN, TEXT_STOPPED, TEXT_NO_SUCH_PAGE, TEXT_NOT_WRITTEN, TEXT_NO_MEMORY };
typedef struct {
    unsigned first, last;      /* The pages, counted from 1. A `last` of 0 is the end. */
    int is_one_place;          /* Only the page that shows `place`; then the two above don't count. */
    uint32_t place;
    int has_pc_letters;        /* 1 for the IBM PC's letters (code page 437), 0 for plain ASCII. */
    int has_backspaces;        /* Bold is struck twice and underline is a `_` struck over the letter, both after a backspace; italic is underlined.
                                  Otherwise these are left out. */
    int (*begin_page)(unsigned page); /* As in PdfWishes: a page of those that are written begins, from 1. Returns 1 to give up. */
    int (*must_stop)(void);    /* Asked at every line. */
    void (*put)(int byte);     /* Takes each byte, if it isn't to go to a file. On DOS these three must always be in memory. */
} TextWishes;
/* `path` only counts if there is no `put`. Returns one of the above. `*replaced` is how many letters had to be written as others. */
int text_pages_write(PrintPages *pages, const char *path, const TextWishes *wishes, uint32_t *replaced);
#endif
