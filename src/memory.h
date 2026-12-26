#ifndef EP_MEMORY_H
#define EP_MEMORY_H
/* All memory the program asks for goes through here, so that it can be counted and limited. */
#include <stddef.h>

/* Like realloc: a null block asks for a new one, size 0 gives it back.
   Returns NULL when there is no more memory; the old block then stays valid. */
void *memory_resize(void *block, size_t size);
void memory_free(void *block);
/* What to ask when there is no more memory, or NULL: it gives back what can be made again, and returns 0 if there was nothing. */
extern int (*memory_short)(void);
unsigned long memory_in_use(void);  /* Bytes handed out now. */
unsigned long memory_most_used(void); /* The most there ever was. */

/* Makes room for `needed` items in a growing list; returns 0 when there is no memory.
   Grows by an eighth, not by doubling, because large lists would waste too much. */
int memory_grow(void **list, size_t *room, size_t needed, size_t item_size);
#endif
