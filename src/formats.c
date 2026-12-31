/* The shared tables of formats, and of changes to formats. */
#include "formats.h"
#include "memory.h"
#include "properties.h"
#include "styles.h"
#include <string.h>

typedef struct {
    uint8_t *bytes;      /* For each format its length, then its bytes. */
    size_t bytes_used, bytes_room;
    uint16_t *places;    /* Where each format begins in `bytes`. */
    size_t count, places_room;
} FormatTable;

/* Numbered from 1. `before` is the change that comes first, or 0. */
typedef struct { uint16_t before, kind; int16_t values[MOST_PROPERTIES]; } StoredChange;
typedef struct { StoredChange *list; size_t count, room; } ChangeTable;

static FormatTable tables[FORMAT_TABLES];
static ChangeTable changes[2]; /* Of letters and of paragraphs. */

/* What changes made of formats lately. Formats, changes and style sheets never become others under the same number, so these stay true
   until all are closed. After a change of a long text each of its formats is asked for hundreds of times. */
enum { KNOWN_RESULTS = 32, OF_PARAGRAPHS = 0x8000 };
typedef struct { uint16_t format, change, result; } KnownResult; /* The format's number also says which table. Change 0 means unused. */
static KnownResult known_results[KNOWN_RESULTS];

/* The formats found last, by a few of their bytes: a Word file has each of its few formats again on every page. Only guesses to try first. */
enum { GUESSES = 32 };
static uint16_t guesses[GUESSES];

int formats_open(void) {
    static const uint8_t no_bytes[1] = {0};
    int table;
    formats_close();
    for (table = 0; table < FORMAT_TABLES; ++table) if (format_number(table, no_bytes, 0) != 0) return 0;
    return 1;
}

void formats_close(void) {
    int table;
    for (table = 0; table < FORMAT_TABLES; ++table) {
        memory_free(tables[table].bytes);
        memory_free(tables[table].places);
    }
    memory_free(changes[0].list);
    memory_free(changes[1].list);
    memset(tables, 0, sizeof tables);
    memset(changes, 0, sizeof changes);
    memset(known_results, 0, sizeof known_results);
}

const uint8_t *format_bytes(int table, unsigned number, size_t *length) {
    static const uint8_t no_bytes[1] = {0};
    const FormatTable *formats = &tables[table];
    const uint8_t *stored;
    if (number >= formats->count) {
        *length = 0;
        return no_bytes;
    }
    stored = formats->bytes + formats->places[number];
    *length = stored[0];
    return stored + 1;
}

/* 1 if a format of a table has these bytes. */
static int is_format(const FormatTable *formats, size_t number, const uint8_t *bytes, size_t length) {
    const uint8_t *stored = formats->bytes + formats->places[number];
    return stored[0] == length && memcmp(stored + 1, bytes, length) == 0;
}

int format_number(int table, const uint8_t *bytes, size_t length) {
    FormatTable *formats = &tables[table];
    size_t number;
    unsigned sum = (unsigned)(table * 11 + length);
    uint16_t *guess;
    if (length > 255) return -1;
    for (number = 0; number < length; number += length / 16 + 1) sum = sum * 5 + bytes[number]; /* Up to 16 bytes are enough. */
    guess = &guesses[(sum ^ sum >> 6) % GUESSES];
    if (*guess < formats->count && is_format(formats, *guess, bytes, length)) return (int)*guess;
    for (number = 0; number < formats->count; ++number)
        if (is_format(formats, number, bytes, length)) { *guess = (uint16_t)number; return (int)number; }
    if (formats->count >= 32000 || formats->bytes_used + length + 1 > 60000u) return -1;
    if (!memory_grow((void **)&formats->places, &formats->places_room, formats->count + 1, sizeof *formats->places) ||
        !memory_grow((void **)&formats->bytes, &formats->bytes_room, formats->bytes_used + length + 1, 1)) return -1;
    *guess = (uint16_t)formats->count;
    formats->places[formats->count] = (uint16_t)formats->bytes_used;
    formats->bytes[formats->bytes_used] = (uint8_t)length;
    memcpy(formats->bytes + formats->bytes_used + 1, bytes, length);
    formats->bytes_used += length + 1;
    return (int)formats->count++;
}

/* Puts a list of properties on top of an older one. */
static void merge_values(int table, StoredChange *wanted, const int *values) {
    const int count = table == LETTER_FORMATS ? (int)LETTER_PROPERTIES : (int)PARAGRAPH_PROPERTIES;
    int property;
    for (property = 0; property < count; ++property) if (values[property] != MIXED) wanted->values[property] = (int16_t)values[property];
    /* All and small capitals share their bits, so one on means the other off, also for later changes. */
    if (table == LETTER_FORMATS && values[CAPITALS] == 1 && values[SMALL_CAPITALS] == MIXED) wanted->values[SMALL_CAPITALS] = 0;
    if (table == LETTER_FORMATS && values[SMALL_CAPITALS] == 1 && values[CAPITALS] == MIXED) wanted->values[CAPITALS] = 0;
}

/* How many of a change's values mean something. */
static int value_count(int kind) {
    static const uint8_t counts[] = {MOST_PROPERTIES, BORDER_VALUES, POSITION_VALUES, HEADER_VALUES, TAB_VALUES, 1, 2};
    return counts[kind];
}

/* 1 if styles were written out already in the same way. A reference to a style always begins a new chain. */
static int has_styles_change(const ChangeTable *known, unsigned number, const FormatChange *change) {
    for (; number; number = known->list[number - 1].before) {
        const StoredChange *stored = &known->list[number - 1];
        if (stored->kind == CHANGE_STYLES && stored->values[0] == change->values[0] && stored->values[1] == change->values[1]) return 1;
    }
    return 0;
}

int change_number(int table, unsigned old_change, const FormatChange *change) {
    ChangeTable *known = &changes[table];
    StoredChange wanted;
    size_t number;
    int value;
    if (change->kind == CHANGE_REFERENCE) old_change = 0; /* Nothing of the old format is left. */
    if (change->kind == CHANGE_STYLES && has_styles_change(known, old_change, change)) return (int)old_change;
    /* What a value does in these two kinds doesn't depend on the others, so that two such changes are one. */
    if (old_change && known->list[old_change - 1].kind == (uint16_t)change->kind &&
        (change->kind == CHANGE_VALUES || change->kind == CHANGE_POSITION)) wanted = known->list[old_change - 1];
    else {
        memset(&wanted, 0, sizeof wanted);
        wanted.kind = (uint16_t)change->kind;
        wanted.before = (uint16_t)old_change;
        for (value = 0; value < MOST_PROPERTIES; ++value) wanted.values[value] = MIXED;
    }
    if (change->kind == CHANGE_VALUES) merge_values(table, &wanted, change->values);
    else for (value = 0; value < value_count(change->kind); ++value)
        if (change->values[value] != MIXED) wanted.values[value] = (int16_t)change->values[value];
    for (number = 0; number < known->count; ++number)
        if (memcmp(&known->list[number], &wanted, sizeof wanted) == 0) return (int)number + 1;
    if (known->count >= 2000 || !memory_grow((void **)&known->list, &known->room, known->count + 1, sizeof *known->list)) return -1;
    known->list[known->count++] = wanted;
    return (int)known->count;
}

/* Applies one change of the list to a format's bytes. Returns the new length or a PROBLEM_. */
static int apply_change(int table, const StoredChange *stored, uint8_t *bytes, size_t length) {
    FormatChange change;
    int value;
    if (stored->kind == CHANGE_REFERENCE) {
        const uint8_t *reference = format_bytes(table, (unsigned)stored->values[0], &length);
        memcpy(bytes, reference, length);
        return (int)length;
    }
    if (stored->kind == CHANGE_STYLES)
        return (int)styles_make_direct(table, (unsigned)stored->values[0], (unsigned)stored->values[1], bytes, length);
    change.kind = stored->kind;
    for (value = 0; value < MOST_PROPERTIES; ++value) change.values[value] = stored->values[value];
    if (table == LETTER_FORMATS) return (int)properties_change(bytes, length, change.values, 1);
    return paragraph_change(bytes, length, &change);
}

int format_changed(int table, unsigned format, unsigned change, int *problem) {
    const StoredChange *list = changes[table].list;
    const uint16_t asked = (uint16_t)(format | (table == LETTER_FORMATS ? 0 : OF_PARAGRAPHS));
    KnownResult *known = &known_results[(format + change * 5) % KNOWN_RESULTS];
    uint8_t bytes[256];
    size_t length, depth = 0, level;
    const uint8_t *stored;
    unsigned number;
    int new_format, has_problem = 0;
    if (problem) *problem = 0;
    if (!change) return (int)format;
    if (known->change == change && known->format == asked) return (int)known->result;
    stored = format_bytes(table, format, &length);
    memcpy(bytes, stored, length);
    for (number = change; number; number = list[number - 1].before) ++depth;
    while (depth--) { /* The oldest first. */
        int result;
        for (number = change, level = 0; level < depth; ++level) number = list[number - 1].before;
        result = apply_change(table, &list[number - 1], bytes, length);
        if (result >= 0) length = (size_t)result;
        else {
            has_problem = 1;
            if (problem && !*problem) *problem = result;
        }
    }
    new_format = format_number(table, bytes, length);
    if (new_format >= 0 && !has_problem) { /* Problems must be told each time. */
        known->format = asked;
        known->change = (uint16_t)change;
        known->result = (uint16_t)new_format;
    }
    return new_format;
}
