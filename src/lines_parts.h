#ifndef EP_LINES_PARTS_H
#define EP_LINES_PARTS_H
/* What lines.c shares with paper_lines.c. */
#include "lines.h"

const uint8_t *letters_shown_at(LineBreaker *breaker, uint32_t place, size_t *length); /* The format with which a letter is shown. */
int letter_columns(LineBreaker *breaker, uint32_t place, int letter); /* The columns a letter takes that isn't a tab. */
int tab_columns(LineBreaker *breaker, unsigned format, uint32_t place, int column, int limit); /* The columns a tab takes, at least one. */
void end_line(TextLine *line, uint32_t end, uint32_t next, int last); /* Sets where a line ends and the next one starts. */
int ends_section(const Document *document, uint32_t place); /* Whether the break before a place ends a section. */
#endif
