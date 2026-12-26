/* Counted memory. Each block starts with its size, so that it can be taken off the count again. */
#include "memory.h"

#include <stdlib.h>

typedef union { size_t size; void *alignment; } BlockHeader;

int (*memory_short)(void);
static unsigned long in_use, most_used;

void *memory_resize(void *block, size_t size) {
    BlockHeader *header = block ? (BlockHeader *)block - 1 : NULL;
    const size_t old_size = header ? header->size : 0;
    if (size == 0) {
        free(header);
        in_use -= old_size;
        return NULL;
    }
    if (size > (size_t)-1 - sizeof *header) return NULL;
    {
        BlockHeader *bigger = realloc(header, sizeof *header + size);
        if (!bigger && memory_short && memory_short()) bigger = realloc(header, sizeof *header + size);
        if (!bigger) return NULL;
        header = bigger;
    }
    header->size = size;
    in_use = in_use - old_size + size;
    if (in_use > most_used) most_used = in_use;
    return header + 1;
}

void memory_free(void *block) { memory_resize(block, 0); }
unsigned long memory_in_use(void) { return in_use; }
unsigned long memory_most_used(void) { return most_used; }

int memory_grow(void **list, size_t *room, size_t needed, size_t item_size) {
    size_t new_room;
    void *bigger;
    if (needed <= *room) return 1;
    new_room = needed + needed / 8 + 8;
    /* On 16-bit DOS a list ends at 64 KB, and sizes wrap around there. */
    if (new_room < needed || new_room > ((size_t)-1 - 16) / item_size) new_room = ((size_t)-1 - 16) / item_size;
    if (new_room < needed) return 0;
    bigger = memory_resize(*list, new_room * item_size);
    if (!bigger) return 0;
    *list = bigger;
    *room = new_room;
    return 1;
}
