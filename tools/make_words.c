/* Packs a spelling list into the portable, page-sized records described by words.h. */
#include "../src/words.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* One distinct spelling, with its case recorded separately from its small letters. */
typedef struct {
    char letters[LONGEST_WORD + 1];
    uint32_t capitals;
    unsigned char form, common, omit;
} Entry;

typedef struct { Entry *items; size_t count, room; } List;

/* Ends the packer with a reason and the input concerned. */
static void fail(const char *reason, const char *name) {
    fprintf(stderr, "make_words: %s: %s\n", reason, name);
    exit(1);
}

/* Orders spellings by small letters, then form, then mixed capital bits. */
static int compare_entries(const void *left, const void *right) {
    const Entry *a = left, *b = right;
    int order = strcmp(a->letters, b->letters);
    if (order) return order;
    if (a->form != b->form) return a->form < b->form ? -1 : 1;
    return a->capitals < b->capitals ? -1 : a->capitals != b->capitals;
}

/* Adds a nonempty line, rejecting bytes or lengths which the format cannot hold. */
static void add_line(List *list, const char *line, size_t length, const char *path) {
    Entry entry;
    uint32_t letters = 0;
    size_t number;
    if (!length) fail("empty word", path);
    memset(&entry, 0, sizeof(entry));
    for (number = 0; number < length; ++number) {
        unsigned char letter = (unsigned char)line[number];
        if (letter != '\'' && !(letter >= 'A' && letter <= 'Z') && !(letter >= 'a' && letter <= 'z'))
            fail("a word has a letter other than A-Z, a-z or apostrophe", path);
        if (letter != '\'') letters |= (uint32_t)1 << number;
        if (letter >= 'A' && letter <= 'Z') { entry.capitals |= (uint32_t)1 << number; letter += 'a' - 'A'; }
        entry.letters[number] = (char)letter;
    }
    entry.form = !entry.capitals ? FORM_SMALL : entry.capitals == 1 ? FORM_CAPITAL :
        entry.capitals == letters ? FORM_ALL_CAPITALS : FORM_MIXED;
    if (list->count == list->room) {
        size_t room = list->room ? list->room * 2 : 1024;
        Entry *items;
        if (room < list->room || room > (size_t)-1 / sizeof(Entry)) fail("too many words", path);
        items = realloc(list->items, room * sizeof(Entry));
        if (!items) fail("no memory", path);
        list->items = items;
        list->room = room;
    }
    list->items[list->count++] = entry;
}

/* Reads LF or CR LF lines, sorts them, and removes identical spellings. */
static List read_list(const char *path) {
    List list = {NULL, 0, 0};
    char line[LONGEST_WORD + 1];
    size_t length = 0, number, kept;
    int byte;
    FILE *input = fopen(path, "rb");
    if (!input) fail("cannot open word list", path);
    while ((byte = fgetc(input)) != EOF) {
        if (byte == '\r') {
            byte = fgetc(input);
            if (byte != '\n') fail("CR must be followed by LF", path);
        }
        if (byte == '\n') { add_line(&list, line, length, path); length = 0; }
        else {
            if (length == LONGEST_WORD) fail("word is too long", path);
            line[length++] = (char)byte;
        }
    }
    if (ferror(input)) fail("cannot read word list", path);
    if (length) add_line(&list, line, length, path);
    if (fclose(input)) fail("cannot close word list", path);
    if (list.count) qsort(list.items, list.count, sizeof(Entry), compare_entries);
    for (number = kept = 0; number < list.count; ++number)
        if (!kept || compare_entries(&list.items[kept - 1], &list.items[number])) list.items[kept++] = list.items[number];
    list.count = kept;
    return list;
}

/* Finds an exact form without using a system's locale or text ordering. */
static Entry *find_entry(List *list, const Entry *wanted) {
    size_t low = 0, high = list->count;
    while (low < high) {
        size_t middle = low + (high - low) / 2;
        int order = compare_entries(&list->items[middle], wanted);
        if (order < 0) low = middle + 1; else high = middle;
    }
    return low < list->count && !compare_entries(&list->items[low], wanted) ? &list->items[low] : NULL;
}

/* Marks common small-letter spellings and possessives supplied by the lookup rule. */
static void mark_entries(List *list, const List *common) {
    size_t number, next_common = 0;
    for (number = 0; number < list->count; ++number) {
        Entry *entry = &list->items[number];
        size_t length = strlen(entry->letters);
        while (next_common < common->count && strcmp(common->items[next_common].letters, entry->letters) < 0) ++next_common;
        entry->common = next_common < common->count && !strcmp(common->items[next_common].letters, entry->letters);
        if (length > 2 && entry->letters[length - 2] == '\'' && entry->letters[length - 1] == 's') {
            Entry base = *entry;
            base.letters[length - 2] = 0;
            base.capitals &= ((uint32_t)1 << (length - 2)) - 1;
            if (find_entry(list, &base)) entry->omit = 1;
        }
    }
}

/* Counts the initial letters which can be put in the four-bit prefix field. */
static unsigned shared_letters(const char *before, const char *after) {
    unsigned shared = 0;
    while (shared < 15 && before[shared] && before[shared] == after[shared]) ++shared;
    return shared;
}

/* Writes a little-endian number, regardless of the build PC's byte order. */
static void put_number(unsigned char *bytes, uint32_t value, unsigned count) {
    while (count--) { *bytes++ = (unsigned char)value; value >>= 8; }
}

/* Writes whole pages and reports any short write. */
static void write_bytes(FILE *output, const void *bytes, size_t length, const char *path) {
    if (fwrite(bytes, 1, length, output) != length) fail("cannot write packed list", path);
}

/* Makes the same blocks twice: first to count and index them, then to write them. */
static unsigned pack_blocks(const List *list, unsigned char *keys, uint32_t *records, FILE *output, const char *path) {
    unsigned char page[WORDS_BLOCK];
    char previous[LONGEST_WORD + 1] = "";
    size_t number = 0;
    unsigned blocks = 0, place = 0;
    *records = 0;
    memset(page, WORD_END, sizeof(page));
    while (number < list->count) {
        size_t end = number + 1, item, group_size = 0;
        unsigned shared;
        while (end < list->count && !strcmp(list->items[number].letters, list->items[end].letters)) ++end;
        for (item = number; item < end; ++item) if (!list->items[item].omit)
            group_size += (group_size ? 1 : 1 + strlen(list->items[item].letters)) +
                (list->items[item].form == FORM_MIXED ? 3 : 0);
        if (!group_size) { number = end; continue; }
        if (group_size > WORDS_BLOCK) fail("the forms of one word do not fit in a block", list->items[number].letters);
        shared = place ? shared_letters(previous, list->items[number].letters) : 0;
        if (place && group_size - shared > WORDS_BLOCK - place) {
            if (output) write_bytes(output, page, sizeof(page), path);
            memset(page, WORD_END, sizeof(page));
            place = 0;
            shared = 0;
        }
        if (!place) {
            size_t length = strlen(list->items[number].letters);
            if (blocks == 65535u) fail("too many blocks", path);
            if (keys) memcpy(keys + (size_t)blocks * WORD_KEY, list->items[number].letters, length < WORD_KEY ? length : WORD_KEY);
            ++blocks;
        }
        for (item = number; item < end; ++item) if (!list->items[item].omit) {
            const Entry *entry = &list->items[item];
            size_t letter, length = strlen(entry->letters);
            int again = item > number && !strcmp(previous, entry->letters);
            page[place++] = (unsigned char)((again ? WORD_AGAIN : shared) | (entry->form << 4) | (entry->common ? WORD_COMMON : 0));
            if (!again) {
                for (letter = shared; letter < length; ++letter) page[place++] = (unsigned char)entry->letters[letter];
                page[place - 1] |= 0x80;
            }
            if (entry->form == FORM_MIXED) { put_number(page + place, entry->capitals, 3); place += 3; }
            strcpy(previous, entry->letters);
            ++*records;
        }
        number = end;
    }
    if (place && output) write_bytes(output, page, sizeof(page), path);
    return blocks;
}

/* Packs the supplied lists and writes a zero-filled header and key pages. */
int main(int argc, char **argv) {
    List list, common = {NULL, 0, 0};
    unsigned char header[WORDS_BLOCK] = {0}, *keys = NULL;
    unsigned blocks;
    uint32_t records;
    size_t key_bytes;
    FILE *output;
    if (argc != 4 && argc != 5) fail("usage: make_words LIST.txt LANGUAGE FILE.lex [common.txt]", "");
    if (strlen(argv[2]) >= WORDS_NAME) fail("language name is too long", argv[2]);
    list = read_list(argv[1]);
    if (argc == 5) common = read_list(argv[4]);
    mark_entries(&list, &common);
    blocks = pack_blocks(&list, NULL, &records, NULL, argv[3]);
    key_bytes = ((size_t)blocks * WORD_KEY + WORDS_BLOCK - 1) / WORDS_BLOCK * WORDS_BLOCK;
    if (key_bytes) {
        keys = calloc(key_bytes, 1);
        if (!keys) fail("no memory for block keys", argv[3]);
    }
    memcpy(header, "EPWORDS1", 8);
    put_number(header + 8, blocks, 2);
    put_number(header + 12, records, 4);
    memcpy(header + 16, argv[2], strlen(argv[2]));
    output = fopen(argv[3], "wb");
    if (!output) fail("cannot create packed list", argv[3]);
    pack_blocks(&list, keys, &records, NULL, argv[3]);
    write_bytes(output, header, sizeof(header), argv[3]);
    if (key_bytes) write_bytes(output, keys, key_bytes, argv[3]);
    pack_blocks(&list, NULL, &records, output, argv[3]);
    if (fclose(output)) fail("cannot close packed list", argv[3]);
    free(keys);
    free(common.items);
    free(list.items);
    return 0;
}
