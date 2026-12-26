/* Layout view works out only the sheets an edit can have changed. This edits a document at random and compares its sheets with
 * those of a fresh start: sheets_check FILE [SEED [STEPS]]. */
#include "../src/printer.h"
#include "../src/edit.h"
#include "../src/sheets.h"
#include "../src/sections.h"
#include "../src/memory.h"
#include "../src/store.h"
#include "../src/style_files.h"
#include "../src/styles.h"
#include "../src/text_file.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t random_state;
static Editor editor;

/* Returns a repeatable number below a limit. */
static uint32_t random_below(uint32_t limit) {
    random_state = random_state * 1664525u + 1013904223u;
    return limit ? (random_state >> 8) % limit : 0;
}

/* A random place that isn't in the middle of a paragraph mark. */
static uint32_t random_place(uint32_t from, uint32_t room) {
    TextReader reader;
    uint32_t place = from + random_below(room);
    if (place > editor.document.length) place = editor.document.length;
    reader_begin(&reader, &editor.document, place);
    if (place && text_byte(&reader, place) == LETTER_LF && text_byte(&reader, place - 1) == LETTER_CR) --place;
    return place;
}

/* Gives some paragraphs a frame, or takes it away, or changes how they stay together. */
static int random_format(uint32_t cursor, uint32_t to) {
    int values[PARAGRAPH_PROPERTIES], property;
    for (property = 0; property < PARAGRAPH_PROPERTIES; ++property) values[property] = MIXED;
    values[KEEP_TOGETHER] = (int)random_below(2);
    values[KEEP_WITH_NEXT] = (int)random_below(2);
    values[SPACE_BEFORE] = 120 * (int)random_below(4);
    values[SPACE_AFTER] = 120 * (int)random_below(4);
    return edit_format_paragraphs(&editor, cursor, cursor, to, values);
}

/* Makes one random change. */
static int random_edit(uint32_t *cursor) {
    const unsigned action = random_below(100);
    uint32_t to;
    if (!random_below(12)) { *cursor = random_place(0, editor.document.length + 1); edit_cursor_moved(&editor); }
    to = random_place(*cursor, 300);
    if (action < 45) return edit_letter(&editor, cursor, random_below(6) ? 'a' + random_below(26) : ' ');
    if (action < 55) return edit_backspace(&editor, cursor);
    if (action < 62) return edit_enter(&editor, cursor);
    if (action < 72) return edit_undo(&editor, cursor);
    if (action < 77) return edit_redo(&editor, cursor);
    if (action < 83) return edit_erase(&editor, cursor, *cursor, to);
    if (action < 88) {
        const int result = edit_copy(&editor, *cursor, to);
        return result == EDIT_DONE ? edit_paste(&editor, cursor, *cursor, *cursor) : result;
    }
    return random_format(*cursor, to);
}

/* Prints one row of a sheet. */
static void print_piece(const char *name, const SheetPiece *piece) {
    printf("%s: line %lu row %d of it, at %d,%d width %d band %d kind %d flags %d\n", name, (unsigned long)piece->start, piece->part, piece->row, piece->left,
           piece->width, piece->band, piece->kind, piece->flags);
}

/* 1 if two sheets are the same in all that is shown. */
static int is_same_sheet(const Sheet *kept, const Sheet *fresh) {
    size_t number;
    for (number = 0; number < kept->count && number < fresh->count; ++number)
        if (memcmp(&kept->pieces[number], &fresh->pieces[number], sizeof *kept->pieces)) {
            print_piece("kept ", &kept->pieces[number]);
            print_piece("fresh", &fresh->pieces[number]);
            return 0;
        }
    if (kept->top != fresh->top || kept->number != fresh->number || kept->height != fresh->height || kept->body_top != fresh->body_top ||
        kept->body_height != fresh->body_height || kept->count != fresh->count || kept->after.first.start != fresh->after.first.start) {
        printf("top %lu %lu number %u %u height %d %d body %d+%d %d+%d rows %u %u next %lu %lu\n", (unsigned long)kept->top, (unsigned long)fresh->top, kept->number,
               fresh->number, kept->height, fresh->height, kept->body_top, kept->body_height, fresh->body_top, fresh->body_height, (unsigned)kept->count,
               (unsigned)fresh->count, (unsigned long)kept->after.first.start, (unsigned long)fresh->after.first.start);
        return 0;
    }
    return 1;
}

/* Compares all sheets. Looks at some out of order, as the window does. */
static int compare(Sheets *kept) {
    Sheets *fresh = sheets_begin(&editor.document);
    unsigned index, okay = 1;
    for (index = random_below(3); index; --index) sheet_get(kept, random_below(sheets_known(kept)));
    for (index = 0; okay; ++index) {
        const Sheet *one = sheet_get(kept, index), *other = sheet_get(fresh, index);
        if (!one && !other) break;
        okay = one && other && is_same_sheet(one, other);
        if (!okay) printf("sheet %u differs: %s\n", index, !one ? "it is missing" : !other ? "it is one too many" : "rows");
        if (okay && one->count) {
            const SheetPiece *piece = &one->pieces[random_below((uint32_t)one->count)], *found;
            if ((piece->flags & PIECE_HAS_TEXT) && !(piece->flags & PIECE_IS_COPY)) {
                const Sheet *sheet = sheet_with(kept, piece->start, &found);
                okay = sheet && found && sheet->index == index && found->start == other->pieces[piece - one->pieces].start;
                if (!okay) printf("sheet %u: a line isn't found\n", index);
            }
        }
    }
    okay = okay && !sheets_failed(kept) && !sheets_failed(fresh);
    sheets_free(fresh);
    return (int)okay;
}

int main(int count, char **arguments) {
    static Document document;
    const char *problem = NULL;
    const unsigned seed = count > 2 ? (unsigned)strtoul(arguments[2], NULL, 10) : 1, steps = count > 3 ? (unsigned)strtoul(arguments[3], NULL, 10) : 400;
    unsigned step;
    uint32_t cursor = 0;
    int okay = 1;
    Sheets *sheets;
    if (count < 2 || !store_open(64) || !formats_open() || !document_open(&document, arguments[1], &problem)) { puts(problem ? problem : "can't start"); return 2; }
    random_state = seed;
    editor_begin(&editor, &document);
    styles_load(&editor, arguments[1]);
    if (count > 4) { /* Lines as this printer breaks them. */
        printer_begin("ep");
        if (printer_choose(arguments[4]) || printer_breaks(1) || !printer_breaks_active()) { puts("no such printer"); return 2; }
    }
    sheets = sheets_begin(&editor.document);
    for (step = 1; step <= steps && okay; ++step) {
        uint32_t from, behind;
        const SheetPiece *piece;
        random_edit(&cursor);
        if (edit_changes(&editor, &from, &behind)) sheets_edited(sheets, from, behind);
        if (random_below(4)) { /* As the window does before the next key. */
            const Sheet *sheet = sheet_with(sheets, cursor, &piece);
            if (sheet) sheets_expect_edit(sheets, sheet->index, cursor);
        }
        for (count = (int)random_below(4); count; --count) sheets_settle(sheets);
        if (step % 5 == 0) okay = compare(sheets);
    }
    if (!okay) printf("step %u seed %u\n", step - 1, seed);
    sheets_free(sheets);
    printer_end();
    editor_free(&editor);
    clipping_free();
    styles_close();
    formats_close();
    store_close();
    if (okay && memory_in_use()) { puts("memory was not freed"); okay = 0; }
    if (okay) puts("same");
    return !okay;
}
