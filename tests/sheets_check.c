/* Layout view works out only the sheets an edit can have changed. This edits a document at random and compares its sheets with
 * those of a fresh start: sheets_check FILE [SEED [STEPS [PRINTER.epf]]]. With a fifth argument it checks the printed pages that
 * are worked out ahead and kept between edits instead; there "-" is the plain printer. */
#include "../src/printer.h"
#include "../src/edit.h"
#include "../src/sheets.h"
#include "../src/sections.h"
#include "../src/paragraph_extras.h"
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

/* Gives a paragraph a frame for text to run around, or puts it back into the text. */
static int random_frame(uint32_t cursor) {
    static const int across[] = {0, -80, -81, -82, 1440}, down[] = {-71, -72, -73, 0};
    FormatChange change;
    const int is_framed = random_below(4) != 0, row = (int)random_below(8);
    change.kind = CHANGE_POSITION;
    change.values[POSITION_ACROSS] = is_framed ? across[random_below(5)] : -80;
    change.values[POSITION_ACROSS_FROM] = is_framed ? (int)random_below(3) : 0;
    change.values[POSITION_DOWN] = !is_framed ? -70 : row < 4 ? down[row] : 240 * (int)random_below(40);
    change.values[POSITION_DOWN_FROM] = is_framed ? (int)random_below(2) : 0;
    change.values[POSITION_WIDTH] = is_framed ? 1440 * (1 + (int)random_below(3)) : -90;
    change.values[POSITION_DISTANCE] = 120 * (int)random_below(3);
    return edit_change_paragraphs(&editor, cursor, cursor, cursor, &change, 1);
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
    return random_below(3) ? random_format(*cursor, to) : random_frame(*cursor);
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

/* Compares all sheets with fresh ones, for paper if there is a unit. Looks at some out of order, as the window does. */
static int compare(Sheets *kept, int unit) {
    Sheets *fresh = unit ? sheets_begin_paper(&editor.document, unit) : sheets_begin(&editor.document);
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
                const uint32_t wanted = piece->start;
                const Sheet *sheet = sheet_with(kept, wanted, &found);
                okay = sheet && found && sheet->index == index && found->start == wanted;
                if (!okay) printf("sheet %u: a line isn't found\n", index);
            }
        }
    }
    /* What is told of a sheet's paper without laying it out. */
    for (index = 0; okay && unit; ++index) {
        const Sheet *other = sheet_get(fresh, index);
        const SheetSection *section = sheet_paper(kept, index);
        okay = !section == !other && (!other || (section->paper_height == other->section.paper_height && section->from == other->section.from));
        if (!okay) printf("the paper of sheet %u differs\n", index);
        if (!other) break;
    }
    okay = okay && !sheets_failed(kept) && !sheets_failed(fresh);
    sheets_free(fresh);
    return (int)okay;
}

/* Stops the counting of sheets now and then, as a key does. */
static int sometimes(void) { return !random_below(40); }

/* Follows the last edit, and prepares for the next one as the window does before a key. */
static void follow(Sheets *sheets, uint32_t cursor, int is_prepared) {
    uint32_t from, behind;
    const SheetPiece *piece;
    const Sheet *sheet;
    if (edit_changes(&editor, &from, &behind)) sheets_edited(sheets, from, behind);
    if (is_prepared && (sheet = sheet_with(sheets, cursor, &piece)) != NULL) sheets_expect_edit(sheets, sheet->index, cursor);
}

/* Types and erases a few letters in one place, as people do: most of them move no line, and then no sheet is laid out again. */
static void type_some(Sheets *sheets, uint32_t *cursor) {
    int letters = 1 + (int)random_below(12);
    *cursor = random_place(0, editor.document.length + 1);
    edit_cursor_moved(&editor);
    follow(sheets, *cursor, 1);
    while (letters--) {
        if (random_below(4)) edit_letter(&editor, cursor, random_below(8) ? 'a' + random_below(26) : ' ');
        else edit_backspace(&editor, cursor);
        follow(sheets, *cursor, 1);
    }
}

/* Hides some text or shows it again: on paper it is left out. */
static int random_hiding(uint32_t cursor) {
    int values[MOST_PROPERTIES], property;
    for (property = 0; property < MOST_PROPERTIES; ++property) values[property] = MIXED;
    values[HIDDEN] = (int)random_below(3) != 0;
    return edit_format_letters(&editor, cursor, cursor, random_place(cursor, random_below(4) ? 300 : 6000), values);
}

/* Stops working ahead after some time, as a key does. */
static uint32_t patience;
static int is_impatient(void) { return patience && !--patience; }

/* Notes the last edit for the kept pages, as the window does. */
static void note_edit(KeptSheets *kept) {
    uint32_t from, behind;
    if (!edit_changes(&editor, &from, &behind)) return;
    if (!kept->has_edits || from < kept->from) kept->from = from;
    if (!kept->has_edits || behind < kept->behind) kept->behind = behind;
    kept->has_edits = 1;
    kept->is_useless = 0;
}

/* Works out all pages, and then changes the first word of one of them, so that it can fit on the page before. Sometimes there
   is hidden text in front of it: then the page before depends on a word that is far behind its end. */
static void edit_page_start(KeptSheets *kept, int unit, uint32_t *cursor) {
    Sheets *sheets;
    int turn;
    for (turn = 0; turn < 2; ++turn) {
        sheets_work_ahead(&editor.document, kept, is_impatient);
        if (!turn) {
            if (unit == 1) printer_breaks(1);
            sheets = sheets_begin_kept(&editor.document, unit, kept);
            *cursor = sheet_get(sheets, random_below(sheets_certain(sheets)))->after.first.start;
            sheets_free(sheets);
            if (unit == 1) printer_breaks(0);
            if (*cursor >= editor.document.length) { *cursor = 0; return; } /* That was the last page. */
            edit_cursor_moved(&editor);
            if (random_below(2)) { /* Hide the text from there on. */
                const uint32_t from = *cursor;
                int values[MOST_PROPERTIES], property, letters = random_below(3) ? 0 : 700; /* More than any line has room for. */
                uint32_t to;
                for (; letters; --letters) edit_letter(&editor, cursor, letters % 7 ? 'n' : ' ');
                to = *cursor > from ? *cursor : random_place(from, 300);
                for (property = 0; property < MOST_PROPERTIES; ++property) values[property] = MIXED;
                values[HIDDEN] = 1;
                edit_format_letters(&editor, from, from, to, values);
                *cursor = to;
                edit_cursor_moved(&editor);
            }
        } else {
            *cursor = random_place(*cursor + random_below(3), 1);
            if (random_below(2)) edit_letter(&editor, cursor, ' ');
            else edit_erase(&editor, cursor, *cursor, random_place(*cursor, 12));
        }
        note_edit(kept);
    }
}

/* Edits the document, notes that as the window does, and works out the printed pages now and then: they must be those of a fresh start. */
static int check_kept(int unit, unsigned steps) {
    static KeptSheets kept;
    uint32_t cursor = 0;
    unsigned step, taken = 0, several = 0; /* How often pages were kept, and how often there was more than one page. */
    int okay = 1, edits;
    for (step = 1; step <= steps && okay; ++step) {
        for (edits = (int)random_below(6); edits; --edits) {
            if (random_below(5)) random_edit(&cursor); else random_hiding(cursor);
            note_edit(&kept);
        }
        patience = 0;
        if (random_below(2)) edit_page_start(&kept, unit, &cursor);
        patience = random_below(3) ? 1 + random_below(3000) : 0;
        sheets_work_ahead(&editor.document, &kept, is_impatient);
        if (random_below(3)) continue;
        { Sheets *sheets;
          if (unit == 1) printer_breaks(1);
          sheets = sheets_begin_kept(&editor.document, unit, &kept);
          taken += sheets_certain(sheets) > 1;
          okay = compare(sheets, unit);
          several += sheets_certain(sheets) > 1;
          if (random_below(2)) sheets_keep(sheets, &kept);
          sheets_free(sheets);
          if (unit == 1) printer_breaks(0); }
    }
    if (!okay) printf("step %u\n", step - 1);
    if (okay && taken < several / 3) { printf("anything was kept only %u times of %u\n", taken, several); okay = 0; }
    return okay;
}

int main(int count, char **arguments) {
    static Document document;
    const char *problem = NULL;
    const unsigned seed = count > 2 ? (unsigned)strtoul(arguments[2], NULL, 10) : 1, steps = count > 3 ? (unsigned)strtoul(arguments[3], NULL, 10) : 400;
    unsigned step;
    uint32_t cursor = 0;
    int okay = 1, turns;
    Sheets *sheets;
    if (count < 2 || !store_open(64) || !formats_open() || !document_open(&document, arguments[1], &problem)) { puts(problem ? problem : "can't start"); return 2; }
    random_state = seed;
    editor_begin(&editor, &document);
    styles_load(&editor, arguments[1]);
    if (count > 5) {
        const int is_plain = !strcmp(arguments[4], "-");
        printer_begin("ep");
        if (printer_choose(is_plain ? "tty.epf" : arguments[4])) { puts("no such printer"); return 2; }
        okay = check_kept(is_plain ? 144 : 1, steps);
        printer_breaks(0);
    }
    if (count == 5) { /* Lines as this printer breaks them. */
        printer_begin("ep");
        if (printer_choose(arguments[4]) || printer_breaks(1) || !printer_breaks_active()) { puts("no such printer"); return 2; }
    }
    sheets = sheets_begin(&editor.document);
    for (step = 1; step <= steps && okay && count <= 5; ++step) {
        random_edit(&cursor);
        follow(sheets, cursor, random_below(4) != 0);
        if (step % 5 == 0 && random_below(3)) {
            okay = compare(sheets, 0);
            type_some(sheets, &cursor);
        }
        for (turns = (int)random_below(4); turns; --turns) sheets_settle(sheets, random_below(2) ? sometimes : NULL);
        if (okay && step % 5 == 0) okay = compare(sheets, 0);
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
