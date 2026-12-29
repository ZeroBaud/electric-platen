/* Keeps what is printed on a page in small blocks of memory, as described in page_list.h. */
#include "page_list.h"
#include "memory.h"
#include <string.h>

enum { BLOCK_BYTES = 2000, LOOK_BYTES = (sizeof(PrintLook) + 1) & ~1u };
enum { ITEM_RUN, ITEM_RUN_LIKE_LAST, ITEM_SHADE, ITEM_PICTURE, HAS_BYTES = 8 }; /* The last is added if each letter of a run fits in one byte. */

struct PageBlock {
    PageBlock *next;
    unsigned used;
    uint16_t bytes[BLOCK_BYTES / 2]; /* Items lie at even places, because letters do. */
};

/* A paper is at most 22 inches in each direction, so that its places in twips fit in 16 bits. Letters, or a name, follow. */
typedef struct {
    uint8_t kind, count;
    int16_t left, top, width, advance; /* A shade has its height and a picture its part in `advance`. */
} Item;

/* Frees the blocks. */
static void free_blocks(PageList *list) {
    while (list->first) {
        PageBlock *next = list->first->next;
        memory_free(list->first);
        list->first = next;
    }
    list->last = NULL;
}

/* Memory for one more block. If there is none, the list is played and emptied first, where that is allowed. */
static PageBlock *new_block(PageList *list) {
    PageBlock *block = memory_resize(NULL, sizeof *block);
    if (block || !list->play_early || !list->first) return block;
    list->play_early(list->context);
    free_blocks(list);
    list->first_look = list->look;
    return memory_resize(NULL, sizeof *block);
}

/* Makes room for some bytes at the end of the list. NULL without memory. */
static void *add_bytes(PageList *list, unsigned size) {
    PageBlock *block = list->last;
    size = (size + 1) & ~1u;
    if (list->has_failed) return NULL;
    if (!block || block->used + size > BLOCK_BYTES) {
        block = new_block(list);
        if (!block) { list->has_failed = 1; return NULL; }
        block->next = NULL;
        block->used = 0;
        if (list->last) list->last->next = block;
        else list->first = block;
        list->last = block;
    }
    block->used += size;
    return (uint8_t *)block->bytes + block->used - size;
}

/* 1 if each letter of a run fits in one byte, as nearly all do. */
static int fits_in_bytes(const PrintRun *run) {
    int number;
    for (number = 0; number < run->count; ++number) if (run->letters[number] > 255) return 0;
    return 1;
}

/* Adds some letters. */
static void record_run(void *context, const PrintRun *run) {
    PageList *list = context;
    const int is_like_last = list->first && !memcmp(&list->look, &run->look, sizeof run->look);
    const int has_bytes = fits_in_bytes(run);
    const unsigned look_size = is_like_last ? 0u : (unsigned)LOOK_BYTES;
    const unsigned letters_size = (unsigned)run->count * (has_bytes ? 1u : (unsigned)sizeof *run->letters);
    Item *item = add_bytes(list, sizeof *item + look_size + letters_size);
    uint8_t *letters;
    int number;
    if (!item) return;
    item->kind = (uint8_t)((is_like_last ? ITEM_RUN_LIKE_LAST : ITEM_RUN) + (has_bytes ? HAS_BYTES : 0));
    item->count = (uint8_t)run->count;
    item->left = (int16_t)run->left;
    item->top = (int16_t)run->top;
    item->width = (int16_t)run->width;
    item->advance = (int16_t)run->advance;
    if (look_size) memcpy(item + 1, &run->look, sizeof run->look);
    letters = (uint8_t *)(item + 1) + look_size;
    if (has_bytes) for (number = 0; number < run->count; ++number) letters[number] = (uint8_t)run->letters[number];
    else memcpy(letters, run->letters, letters_size);
    list->look = run->look;
}

/* Adds a gray area. */
static void record_shade(void *context, const PrintShade *shade) {
    Item *item = add_bytes(context, sizeof *item);
    if (!item) return;
    item->kind = ITEM_SHADE;
    item->count = (uint8_t)shade->percent;
    item->left = (int16_t)shade->left;
    item->top = (int16_t)shade->top;
    item->width = (int16_t)shade->width;
    item->advance = (int16_t)shade->height;
}

/* Adds a row of a picture: how many there are, and then the name. */
static void record_picture(void *context, const PrintPicture *picture) {
    const unsigned length = (unsigned)strlen(picture->name) + 1;
    Item *item = add_bytes(context, sizeof *item + sizeof(uint16_t) + length);
    if (!item) return;
    item->kind = ITEM_PICTURE;
    item->count = (uint8_t)length; /* Names have less than 82 letters: see print_pages.c. */
    item->left = (int16_t)picture->left;
    item->top = (int16_t)picture->top;
    item->width = (int16_t)picture->width;
    item->advance = (int16_t)picture->part;
    *(uint16_t *)(item + 1) = (uint16_t)picture->parts;
    memcpy((uint16_t *)(item + 1) + 1, picture->name, length);
}

int page_list_record(PageList *list, PrintPages *pages, unsigned page, int32_t from, int32_t until) {
    PrintOutput output;
    output.context = list;
    output.run = record_run;
    output.shade = record_shade;
    output.picture = record_picture;
    output.from = from;
    output.until = until;
    return print_page(pages, page, &output);
}

/* 1 if a line isn't in the part that is wanted. */
static int is_outside(const Item *item, const PrintOutput *output) {
    return output->until && ((int32_t)item->top >= output->until || (int32_t)item->top + PRINT_ROW <= output->from);
}

/* Hands over one item, unless it isn't wanted, and returns its size. */
static unsigned play_item(const Item *item, PrintLook *look, const PrintOutput *output) {
    const uint16_t *more = (const uint16_t *)(item + 1);
    unsigned size = sizeof *item;
    if (item->kind == ITEM_SHADE) {
        PrintShade shade;
        shade.left = item->left;
        shade.top = item->top;
        shade.width = item->width;
        shade.height = item->advance;
        shade.percent = item->count;
        if (output->shade) output->shade(output->context, &shade);
    } else if (item->kind == ITEM_PICTURE) {
        PrintPicture picture;
        picture.left = item->left;
        picture.top = item->top;
        picture.width = item->width;
        picture.part = item->advance;
        picture.parts = *more;
        picture.name = (const char *)(more + 1);
        size += (unsigned)sizeof *more + item->count;
        if (output->picture && !is_outside(item, output)) output->picture(output->context, &picture);
    } else {
        PrintRun run;
        uint16_t letters[MOST_RUN_LETTERS];
        const int has_bytes = item->kind & HAS_BYTES;
        int number;
        if ((item->kind & ~HAS_BYTES) == ITEM_RUN) {
            memcpy(look, more, sizeof *look);
            more += LOOK_BYTES / 2;
            size += LOOK_BYTES;
        }
        size += (unsigned)item->count * (has_bytes ? 1u : (unsigned)sizeof *more);
        if (!output->run || is_outside(item, output)) return (size + 1) & ~1u;
        run.left = item->left;
        run.top = item->top;
        run.width = item->width;
        run.advance = item->advance;
        if (has_bytes) for (number = 0; number < item->count; ++number) letters[number] = ((const uint8_t *)more)[number];
        run.letters = has_bytes ? letters : more;
        run.count = item->count;
        run.look = *look;
        output->run(output->context, &run);
    }
    return (size + 1) & ~1u;
}

void page_list_play(const PageList *list, const PrintOutput *output) {
    const PageBlock *block;
    unsigned place;
    PrintLook look;
    look = list->first_look;
    for (block = list->first; block; block = block->next)
        for (place = 0; place < block->used; ) place += play_item((const Item *)((const uint8_t *)block->bytes + place), &look, output);
}

void page_list_free(PageList *list) {
    free_blocks(list);
    memset(list, 0, sizeof *list);
}
