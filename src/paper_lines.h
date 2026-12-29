#ifndef EP_PAPER_LINES_H
#define EP_PAPER_LINES_H
/* Breaks lines as they will be on paper: without hidden text, and in the printer's own letter widths if it has any.
 * On DOS this is loaded together with sheets.c and print_pages.c, and only used by them and by lines.c while they are there. */
#include "lines.h"

int paper_leaves_out(LineBreaker *breaker, uint32_t place, int letter); /* 1 if the letter isn't printed. */
const PaperLook *paper_look(LineBreaker *breaker, uint32_t place);      /* Good until the next call. */
/* The width of a letter that isn't a tab, and of one that stands for others. */
int paper_width(LineBreaker *breaker, uint32_t place, int letter);
int paper_letter_width(LineBreaker *breaker, uint32_t place, int letter);
int small_capital_size(int half_points);
/* The next paragraph from a paragraph's start on that isn't hidden altogether, or 0xFFFFFFFF. */
uint32_t paper_paragraph(LineBreaker *breaker, uint32_t start);
/* A place in the paragraph above one that starts at a place other than 0; or 0xFFFFFFFF if all above are hidden. */
uint32_t paper_place_above(LineBreaker *breaker, uint32_t start);
void paper_begin_paragraph(LineBreaker *breaker, uint32_t place);       /* Must be called before one of its lines is broken. */
void paper_align_line(LineBreaker *breaker, TextLine *line, int alignment); /* Aligns paper text. */
int paper_line_overflow(LineBreaker *breaker, const TextLine *line); /* Width beyond the page. */
void paper_measure_behind(LineBreaker *breaker, uint32_t place, int most, int32_t *all, int32_t *before_point); /* Text after a tab. */
unsigned paper_run(LineBreaker *breaker, uint32_t place, const uint8_t **bytes, int *width, const uint16_t **table); /* Ordinary bytes with common or table widths. */
void paper_find_end(LineBreaker *breaker, TextLine *line);              /* Where a line ends, as if it were aligned left. */
/* The same for the screen, in screen_lines.c. */
const PaperLook *screen_look(LineBreaker *breaker, uint32_t place);
uint32_t screen_paragraph(LineBreaker *breaker, uint32_t start);
uint32_t screen_place_above(LineBreaker *breaker, uint32_t start);
void screen_begin_paragraph(LineBreaker *breaker, uint32_t place);
void screen_align_line(LineBreaker *breaker, TextLine *line, int alignment);
void screen_measure_behind(LineBreaker *breaker, uint32_t place, int most, int32_t *all, int32_t *before_point);
/* Screen equivalents retain visible soft hyphens and use the paper exceptions for notes and pictures. */
int screen_leaves_out(LineBreaker *breaker, uint32_t place, int letter);
const uint8_t *screen_text_run(LineBreaker *breaker, uint32_t *place, unsigned *count);
uint32_t screen_line_start(LineBreaker *breaker, uint32_t start);
#endif
