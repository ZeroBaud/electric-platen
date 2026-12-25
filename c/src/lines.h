#ifndef EP_LINES_H
#define EP_LINES_H
/* Breaks a paragraph into screen lines for Draft view, one at a time and without keeping them. */
#include "document.h"

typedef struct {
    size_t start, end; /* The bytes of text to show. */
    size_t next;       /* Where the next line starts. */
    int indent;        /* Empty columns before the text. */
    int last;          /* 1 if the paragraph has no more lines. */
} TextLine;

/* The line that starts at `start` (0 for the first), in a window `columns` wide (at least 10). */
TextLine line_from(const Document *document, const Paragraph *paragraph, size_t start, int columns);
/* The column after a letter that stands in `column`, counted from the window's left edge. Soft hyphens take none. */
int column_after(uint32_t letter, int column);
#endif
