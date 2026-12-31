#ifndef EP_PROGRESS_H
#define EP_PROGRESS_H
/* A box for work that goes through the pages of a document and can take long: how far it is, how long it will still take, and that
   it goes on at all. It only appears when the work has taken a second. The caller draws the screen anew afterwards.
   On DOS this must always stay in memory, since the work asks for it at every line. */
#include <stddef.h>
#include <stdint.h>

void progress_begin(const char *title, unsigned pages); /* 0 pages: how many there are isn't known. The title must stay. */
/* A page begins, counted from 1; behind the last one, whatever is left to do. Returns 1 if the user gave up. */
int progress_page(unsigned page);
/* To be called often, about once for every line. Returns 1, from then on always, if the user gave up. */
int progress_step(void);
/* The same while something outside, such as a printer, holds up the work. After three seconds the box says why; the text must stay.
   NULL when the work goes on. */
int progress_wait(const char *why);
/* Adds a time in words, such as "9 minutes". */
void progress_add_time(char *text, uint32_t seconds);
#endif
