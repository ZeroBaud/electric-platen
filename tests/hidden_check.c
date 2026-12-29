/* Compare hidden screen lines with an independently erased copy, then exercise deletion and search safety. */
#include "../src/edit.h"
#include "../src/hidden_text.h"
#include "../src/lines.h"
#include "../src/paper_lines.h"
#include "../src/sheets.h"
#include "../src/entries.h"
#include "../src/insert.h"
#include "../src/properties.h"
#include "../src/printer.h"
#include "../src/search.h"
#include "../src/store.h"
#include "../src/memory.h"
#include "../src/view_settings.h"
#include "../src/word_file.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint8_t hidden_bytes[8192], erased_bytes[8192]; /* Test fixtures only; production keeps no per-letter table. */
static uint32_t mapped[8193]; /* Original boundaries mapped onto the erased copy. */

/* Apply one property while leaving all other stored formatting alone. */
static void property(Editor *editor, uint32_t from, uint32_t until, int kind, int value) {
    int values[MOST_PROPERTIES], number;
    for (number = 0; number < MOST_PROPERTIES; ++number) values[number] = MIXED;
    values[kind] = value;
    assert(edit_format_letters(editor, until, from, until, values) >= 0);
}

/* Brackets mark hidden fixture text, and newlines enter real paragraph marks. Adjacent brackets get different looks. */
static void fixture(Editor *editor, const char *text) {
    Document document;
    uint32_t cursor = 0, place;
    unsigned start = 0, format = BOLD;
    int hidden = 0;
    assert(document_begin(&document)); editor_begin(editor, &document);
    memset(hidden_bytes, 0, sizeof hidden_bytes);
    for (; *text; ++text) {
        if (*text == '[') { hidden = 1; continue; }
        if (*text == ']') { hidden = 0; continue; }
        place = cursor;
        if (*text == '\n') assert(edit_enter(editor, &cursor) == EDIT_DONE);
        else assert(edit_letter(editor, &cursor, (uint8_t)*text) == EDIT_DONE);
        assert(cursor < sizeof hidden_bytes);
        while (place < cursor) hidden_bytes[place++] = (uint8_t)hidden;
    }
    for (place = 0; place < cursor;) {
        if (!hidden_bytes[place]) { ++place; continue; }
        start = (unsigned)place;
        while (place < cursor && hidden_bytes[place]) ++place;
        property(editor, start, place, HIDDEN, 1);
        /* Split every hidden stretch into different adjacent formats. */
        if (place - start > 1) property(editor, start, start + (place - start) / 2, format, 1);
        format = format == BOLD ? ITALIC : BOLD;
    }
    edit_cursor_moved(editor);
}

/* Erase hidden text independently, retaining structural paragraph marks exactly when paper retains their row. */
static void erased_copy(Editor *copy, const Editor *source) {
    Document document;
    TextReader reader;
    LineBreaker paper;
    uint32_t cursor = 0, place = 0, next, end;
    const uint32_t length = source->document.length;
    assert(document_begin(&document)); editor_begin(copy, &document);
    assert(edit_copy(source, 0, length) == EDIT_DONE);
    assert(edit_paste(copy, &cursor, 0, 0) == EDIT_DONE);
    memcpy(erased_bytes, hidden_bytes, sizeof erased_bytes);
    reader_begin(&reader, &source->document, 0);
    lines_begin_paper(&paper, &source->document, 144);
    while (place < length) {
        next = paragraph_next(&reader, place);
        if (next <= place || next > length) next = length;
        end = next;
        if (next >= 2 && text_byte(&reader, next - 2) == LETTER_CR && text_byte(&reader, next - 1) == LETTER_LF) end -= 2;
        if (paper_paragraph(&paper, place) == place) {
            while (end < next) erased_bytes[end++] = 0;
        } else if (paper_paragraph(&paper, place) == 0xFFFFFFFFul && place >= 2) {
            /* Paper drops a wholly hidden final paragraph rather than creating a new empty one. */
            erased_bytes[place - 2] = erased_bytes[place - 1] = 1;
        }
        place = next;
    }
    mapped[0] = 0;
    for (place = 0; place < length; ++place) mapped[place + 1] = mapped[place] + !erased_bytes[place];
    for (place = length; place;) {
        if (!erased_bytes[place - 1]) { --place; continue; }
        end = place;
        while (place && erased_bytes[place - 1]) --place;
        assert(edit_erase(copy, &cursor, place, end) == EDIT_DONE);
    }
}

/* Compare each line's text, widths and extra rows, with no prediction of where words should wrap. */
static void compare_lines(const Editor *source, const Editor *copy, int width) {
    LineBreaker original, erased;
    uint32_t start = 0, other = 0;
    unsigned lines = 0;
    view_settings.hidden_text = 0; lines_begin(&original, &source->document);
    view_settings.hidden_text = 1; lines_begin(&erased, &copy->document);
    original.layout_width = erased.layout_width = width;
    for (;;) {
        TextLine line = line_from(&original, start), reference = line_from(&erased, other);
        LineWalk walk, reference_walk;
        uint32_t place, expected = reference.start;
        assert(++lines < 1000);
        assert(mapped[line.start] == reference.start);
        walk_begin(&walk, &line); walk_begin(&reference_walk, &reference);
        for (place = line.start; place < line.end; ++place) {
            const int letter = text_byte(&original.text, place);
            if (screen_leaves_out(&original, place, letter)) continue;
            assert(expected < reference.end);
            assert(letter == text_byte(&erased.text, expected));
            walk_letter(&original, &walk, place, letter);
            walk_letter(&erased, &reference_walk, expected++, letter);
        }
        assert(expected == reference.end);
        assert(WALK_COLUMN(&walk) == WALK_COLUMN(&reference_walk));
        if (line.last != reference.last || line.final != reference.final) fprintf(stderr,"flags: width %d line %lu..%lu next %lu %d/%d, ref %lu..%lu next %lu %d/%d\n",width,(unsigned long)line.start,(unsigned long)line.end,(unsigned long)line.next,line.last,line.final,(unsigned long)reference.start,(unsigned long)reference.end,(unsigned long)reference.next,reference.last,reference.final);
        assert(line.last == reference.last && line.final == reference.final);
        assert(rows_above(&line) == rows_above(&reference) && rows_below(&line) == rows_below(&reference));
        if (line.final) { start = line.start; break; }
        assert(line.next > start && reference.next > other);
        if (mapped[line.next] != reference.next) fprintf(stderr, "next: length %lu width %d, line %lu..%lu next %lu => %lu, ref %lu..%lu next %lu\n",
            (unsigned long)source->document.length, width, (unsigned long)line.start, (unsigned long)line.end,
            (unsigned long)line.next, (unsigned long)mapped[line.next], (unsigned long)reference.start,
            (unsigned long)reference.end, (unsigned long)reference.next);
        assert(mapped[line.next] == reference.next);
        start = line.next; other = reference.next;
    }
    view_settings.hidden_text = 0;
    /* Moving upward must not resurrect an omitted paragraph. */
    {
        const uint32_t containing = line_containing(&original, source->document.length);
        if (containing != start) fprintf(stderr, "end line: length %lu, width %d, got %lu, expected %lu\n",
            (unsigned long)source->document.length, width, (unsigned long)containing, (unsigned long)start);
        assert(containing == start);
    }
    if (lines > 1) assert(lines_back(&original, start, 1) < start);
}

/* Both layouts must place the same rows on the same sheets after removing hidden text. */
static void compare_sheets(const Editor *source, const Editor *copy) {
    Sheets *original, *erased;
    unsigned page = 0;
    view_settings.hidden_text = 0; original = sheets_begin(&source->document);
    view_settings.hidden_text = 1; erased = sheets_begin(&copy->document);
    assert(original && erased && sheets_settle(original, NULL) && sheets_settle(erased, NULL));
    assert(sheets_known(original) == sheets_known(erased));
    for (; page < sheets_known(original); ++page) {
        const Sheet *sheet = sheet_get(original, page), *reference = sheet_get(erased, page);
        size_t number;
        assert(sheet && reference && sheet->count == reference->count);
        for (number = 0; number < sheet->count; ++number) {
            const SheetPiece *piece = &sheet->pieces[number], *other = &reference->pieces[number];
            assert(mapped[piece->start] == other->start);
            assert(piece->part == other->part && piece->row == other->row && piece->left == other->left && piece->kind == other->kind);
        }
    }
    sheets_free(original); sheets_free(erased);
}

/* Hidden text at every boundary, including all-hidden paragraphs and differently formatted adjacent runs. */
static void differential(void) {
    static const char *const cases[] = {
        "[everything]", "[first\nsecond\n]", "[first]\nvisible[end]", "[first\n]visible\n[hidden]\nlast[tail]",
        "[start]one[secret][different] two [end]\nnext", "one\n[whole\n]two\n[tail]",
        "one [hidden words]two three four five six seven [wide]eight nine ten eleven twelve thirteen fourteen\nlast",
        "[.i.entry;]visible [.c.contents;]words\n[only]\n", "a[\t]b\n[tail]", "[prefix]one [hidden]two three four five six [end]\n"
    };
    unsigned number, alignment;
    for (number = 0; number < sizeof cases / sizeof *cases; ++number) {
        Editor source, copy;
        view_settings.hidden_text = 1;
        fixture(&source, cases[number]); erased_copy(&copy, &source);


        for (alignment = ALIGN_LEFT; alignment <= ALIGN_JUSTIFIED; ++alignment) {
            int values[MOST_PROPERTIES], property_number;
            TextReader reader;
            reader_begin(&reader, &source.document, 0);
            if (alignment && (!copy.document.length || text_byte(&reader, source.document.length - 1) != LETTER_LF)) break;
            for (property_number = 0; property_number < MOST_PROPERTIES; ++property_number) values[property_number] = MIXED;
            values[ALIGNMENT] = (int)alignment;
            if (alignment) {
                assert(edit_format_paragraphs(&source, 0, 0, source.document.length - 2, values) >= 0);
                assert(edit_format_paragraphs(&copy, 0, 0, copy.document.length - 2, values) >= 0);
            }
            compare_lines(&source, &copy, 0); compare_lines(&source, &copy, 12);
            compare_sheets(&source, &copy);
        }
        editor_free(&source); editor_free(&copy);
    }
}

/* Randomly combine words, marks and hidden runs, comparing the complete row and page sequences. */
static void random_differential(void) {
    unsigned seed;
    for (seed = 1; seed <= 60; ++seed) {
        static char text[2400];
        uint32_t state = seed, count;
        unsigned written = 0;
        int hidden = 0;
        Editor source, copy;
        for (count = 0; count < 700; ++count) {
            state = state * 1664525ul + 1013904223ul;
            if ((state >> 16) % 19 == 0) { text[written++] = hidden ? ']' : '['; hidden = !hidden; }
            text[written++] = (state >> 24) % 17 == 0 ? '\n' : (state >> 24) % 5 == 0 ? ' ' : (char)('a' + state % 26);
        }
        if (hidden) text[written++] = ']';
        text[written] = 0;
        view_settings.hidden_text = 1; fixture(&source, text); erased_copy(&copy, &source);
        compare_lines(&source, &copy, 0); compare_lines(&source, &copy, 12); compare_sheets(&source, &copy);
        editor_free(&source); editor_free(&copy);
    }
}

/* Hash the paper rows so changing a screen choice cannot silently alter printing or remembered preview pages. */
static uint32_t paper_sum(Sheets *sheets) {
    uint32_t sum = 1;
    unsigned page;
    assert(sheets && sheets_settle(sheets, NULL));
    for (page = 0; page < sheets_known(sheets); ++page) {
        const Sheet *sheet = sheet_get(sheets, page);
        size_t number;
        sum = sum * 31 + sheet->count;
        for (number = 0; number < sheet->count; ++number) {
            const SheetPiece *piece = &sheet->pieces[number];
            sum = sum * 31 + piece->start;
            sum = sum * 31 + (unsigned)piece->row;
            sum = sum * 31 + (unsigned)piece->left;
            sum = sum * 31 + (unsigned)piece->part;
        }
    }
    return sum;
}

/* Reopen kept paper sheets after toggling both ways, without treating the choice as a document edit. */
static void unchanged_paper(const Editor *editor) {
    KeptSheets kept;
    Sheets *sheets;
    uint32_t before;
    memset(&kept, 0, sizeof kept);
    view_settings.hidden_text = 1; sheets = sheets_begin_paper(&editor->document, 144);
    before = paper_sum(sheets); sheets_keep(sheets, &kept); sheets_free(sheets);
    assert(kept.is_valid);
    view_settings.hidden_text = 0; sheets = sheets_begin_kept(&editor->document, 144, &kept);
    assert(paper_sum(sheets) == before); sheets_free(sheets);
    view_settings.hidden_text = 1; sheets = sheets_begin_paper(&editor->document, 144);
    assert(paper_sum(sheets) == before); sheets_free(sheets);
}

/* A newly visible word deep inside hidden text can pull words onto an earlier cached line. */
static void cached_hidden_edit(void) {
    static char text[5300];
    Editor editor;
    Sheets *kept, *fresh;
    uint32_t from, behind;
    unsigned written = 0, count, page;
    for (count = 0; count < 55; ++count) text[written++] = 'a';
    text[written++] = ' '; text[written++] = '[';
    for (count = 0; count < 5000; ++count) text[written++] = count == 2501 ? ' ' : 'b';
    strcpy(text + written, "]larger\nlast");
    view_settings.hidden_text = 1; fixture(&editor, text);
    (void)edit_changes(&editor, &from, &behind);
    view_settings.hidden_text = 0; kept = sheets_begin(&editor.document);
    assert(kept && sheets_settle(kept, NULL));
    property(&editor, 56 + 2500, 56 + 2502, HIDDEN, 0);
    assert(edit_changes(&editor, &from, &behind)); sheets_edited(kept, from, behind);
    assert(sheets_settle(kept, NULL)); fresh = sheets_begin(&editor.document);
    assert(fresh && sheets_settle(fresh, NULL) && sheets_known(kept) == sheets_known(fresh));
    for (page = 0; page < sheets_known(kept); ++page) {
        const Sheet *sheet = sheet_get(kept, page), *reference = sheet_get(fresh, page);
        size_t number;
        assert(sheet && reference && sheet->count == reference->count);
        for (number = 0; number < sheet->count; ++number) {
            const SheetPiece *piece = &sheet->pieces[number], *other = &reference->pieces[number];
            assert(piece->start == other->start && piece->row == other->row && piece->part == other->part && piece->width == other->width);
        }
    }
    sheets_free(kept); sheets_free(fresh); editor_free(&editor);
}

/* Deletion beside hidden text preserves it, selections remove it, and search never replaces it unseen. */
static void safety(void) {
    Editor editor;
    TextReader reader;
    Search search;
    uint32_t cursor, found;
    int wrapped;
    view_settings.hidden_text = 1; fixture(&editor, "a[secret]b");
    view_settings.hidden_text = 0;
    cursor = 1; assert(edit_delete(&editor, &cursor) == EDIT_DONE);
    reader_begin(&reader, &editor.document, 0); assert(editor.document.length == 7 && text_byte(&reader, 6) == 't');
    assert(edit_undo(&editor, &cursor) == EDIT_DONE);
    cursor = 7; assert(edit_backspace(&editor, &cursor) == EDIT_DONE);
    reader_begin(&reader, &editor.document, 0); assert(editor.document.length == 7 && text_byte(&reader, 0) == 's');
    assert(edit_undo(&editor, &cursor) == EDIT_DONE);
    memset(&search, 0, sizeof search);
    search.wanted.length = 6;
    { int number; for (number = 0; number < 6; ++number) search.wanted.letters[number] = (uint16_t)"secret"[number]; }
    search.replacement.length = 1; search.replacement.letters[0] = 'z';
    assert(!search_find(&search, &editor.document, 0, &found, &wrapped));
    search.up = 1; assert(!search_find(&search, &editor.document, 8, &found, &wrapped));
    assert(search_replace(&search, &editor, &cursor, 1, 7) == EDIT_NOTHING);
    assert(search_replace_all(&search, &editor, &cursor) == 0);
    view_settings.hidden_text = 1; assert(search_find(&search, &editor.document, 0, &found, &wrapped) && found == 1);
    view_settings.hidden_text = 0; assert(edit_erase(&editor, &cursor, 0, 8) == EDIT_DONE && !editor.document.length);
    assert(edit_undo(&editor, &cursor) == EDIT_DONE && editor.document.length == 8);
    editor_free(&editor);
    view_settings.hidden_text = 1; fixture(&editor, "a[secret] b");
    view_settings.hidden_text = 0; memset(&search, 0, sizeof search);
    search.wanted.length = 1; search.wanted.letters[0] = 'a'; search.whole_word = 1;
    assert(search_find(&search, &editor.document, 0, &found, &wrapped) && found == 0);
    editor_free(&editor);
}

/* Notes keep their numbers and paper's row exception even when their containing text is hidden. */
static void notes_and_index(void) {
    Editor editor;
    LineBreaker breaker;
    TextLine line;
    const char *problem;
    uint32_t cursor = 0, moved;
    view_settings.hidden_text = 1; fixture(&editor, "visible text");
    assert(mark_index_entry(&editor, &cursor, 0, "entry", "", &moved, &problem) == EDIT_DONE);
    assert(marked_entries(&editor, LIST_INDEX, NULL) == 1);
    assert(insert_note(&editor, &cursor, moved, NULL, "") == EDIT_DONE);
    assert(edit_letter(&editor, &cursor, 'n') == EDIT_DONE);
    property(&editor, 0, editor.document.length, HIDDEN, 1);
    view_settings.hidden_text = 0; lines_begin(&breaker, &editor.document);
    line = line_from(&breaker, 0);
    assert(line.start < editor.document.main_end && line.next > line.start);
    assert(marked_entries(&editor, LIST_INDEX, NULL) == 1);
    assert(editor.document.link_count >= 2);
    unchanged_paper(&editor);
    editor_free(&editor);
}

/* Save with either choice, then reopen and verify every stored byte and every hidden property. */
static void save_everything(const char *folder) {
    Editor source;
    unsigned shown;
    view_settings.hidden_text = 1; fixture(&source, "[start]visible[secret]\n[end]");
    for (shown = 0; shown < 2; ++shown) {
        char path[512];
        Document reopened;
        TextReader original, saved;
        const char *problem = NULL;
        uint32_t place;
        snprintf(path, sizeof path, "%s/hidden-%u.DOC", folder, shown);
        view_settings.hidden_text = (uint8_t)shown;
        assert(word_save(&source.document, path, 0, &problem));
        assert(word_open(&reopened, path, &problem));
        assert(reopened.length == source.document.length);
        reader_begin(&original, &source.document, 0); reader_begin(&saved, &reopened, 0);
        for (place = 0; place < reopened.length; ++place) {
            uint32_t from, until;
            const int hidden = hidden_range(&original, place, &from, &until);
            assert(text_byte(&original, place) == text_byte(&saved, place));
            assert(hidden_range(&saved, place, &from, &until) == hidden);
        }
        document_free(&reopened);
    }
    editor_free(&source);
}

/* Keep the regression small and independent of external samples and configuration. */
int main(int count, char **arguments) {
    assert(count == 2);
    assert(store_open(16) && formats_open());
    assert(!printer_begin("ep"));
    differential(); random_differential(); cached_hidden_edit(); safety(); notes_and_index(); save_everything(arguments[1]);
    clipping_free(); printer_end(); formats_close(); store_close();
    assert(!memory_in_use()); puts("same"); return 0;
}
