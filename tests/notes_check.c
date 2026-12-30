/* Checks that moving notes out of the main flow neither loses nor repeats their words. */
#define main sheets_random_main
#include "sheets_check.c"
#undef main
#include "../src/insert.h"

/* Checks coverage, reference pages, text bounds and finding the editable rows in each layout. */
static int check_notes(int unit) {
    const Document *document = &editor.document;
    Sheets *sheets = unit ? sheets_begin_paper(document, unit) : sheets_begin(document);
    uint8_t *shown = memory_resize(NULL, (size_t)(document->length - document->main_end + 1));
    unsigned *references = memory_resize(NULL, (document->link_count + 1) * sizeof *references);
    unsigned index, order = 0;
    size_t number;
    int okay = sheets && shown && references;
    if (!okay) goto done;
    memset(shown, 0, (size_t)(document->length - document->main_end + 1));
    memset(references, 0, (document->link_count + 1) * sizeof *references);
    for (index = 0; index < 2000; ++index) {
        const Sheet *sheet = sheet_get(sheets, index);
        if (!sheet) break;
        for (number = 0; number < sheet->count; ++number) {
            const SheetPiece piece = sheet->pieces[number];
            uint32_t next, place;
            unsigned format, note = 0;
            size_t link;
            if (piece.flags & (PIECE_IS_COPY | PIECE_IS_SOURCE)) continue;
            if (piece.row < sheet->body_top || piece.row >= sheet->body_top + sheet->body_height) {
                printf("row outside text area: page %u row %d\n", index, piece.row); okay = 0; goto done;
            }
            if (!(piece.flags & PIECE_HAS_TEXT)) continue;
            piece_facts(sheets, sheet, &piece, &next, &format);
            if (next == 0xFFFFFFFFul) next = document->length;
            for (link = 0; link < document->link_count; ++link) {
                const Link *at = &document->links[link];
                if (at->kind == NOTE_NUMBER) {
                    ++note;
                    if (at->place >= piece.start && at->place < next) references[note] = index + 1;
                }
            }
            if (piece.start < document->main_end) continue;
            for (place = piece.start; place < next && place < document->length; ++place)
                if (shown[place - document->main_end]++) {
                    printf("repeated note byte %lu on page %u\n", (unsigned long)place, index); okay = 0; goto done;
                }
        }
    }
    if (index == 2000 || sheets_failed(sheets)) { puts("layout made no progress"); okay = 0; goto done; }
    for (number = 0; number < document->link_count; ++number) {
        const Link *link = &document->links[number];
        const SheetPiece *piece;
        const Sheet *sheet;
        uint32_t reference = 0;
        unsigned ordinal = 0;
        size_t other;
        SheetSection section;
        if (link->kind != NOTE_TEXT) continue;
        ++order;
        for (other = 0; other < document->link_count; ++other)
            if (document->links[other].kind == NOTE_NUMBER && ++ordinal == order) {
                reference = document->links[other].place; break;
            }
        sheet_section(document, reference, &section);
        sheet = sheet_with(sheets, link->place, &piece);
        if (!sheet || !piece || sheet->index + 1 < references[order] || !references[order] ||
            (!section.end_notes && sheet->index + 1 != references[order])) {
            printf("note %u not with its number: reference page %u, text page %u, end notes %d\n",
                order, references[order], sheet ? sheet->index + 1 : 0, section.end_notes); okay = 0; goto done;
        }
    }
    { uint32_t place;
      for (place = document->main_end; place < document->length; ++place)
          if (!shown[place - document->main_end]) {
              printf("missing note byte %lu\n", (unsigned long)place); okay = 0; break;
          } }
done:
    sheets_free(sheets);
    memory_free(shown);
    memory_free(references);
    return okay;
}

/* Makes short pages with an overlong note, a later annotation, and references near a column's foot. */
static int make_rules_document(Document *document) {
    char words[1601];
    uint32_t cursor = 0;
    int32_t values[MOST_SECTION_VALUES];
    int number;
    if (!document_begin(document)) return 0;
    editor_begin(&editor, document);
    for (number = 0; number < 20; ++number) {
        edit_letter(&editor, &cursor, 'b'); edit_letter(&editor, &cursor, 'o');
        edit_letter(&editor, &cursor, 'd'); edit_letter(&editor, &cursor, 'y');
        edit_enter(&editor, &cursor);
    }
    for (number = 0; number < MOST_SECTION_VALUES; ++number) values[number] = SECTION_MIXED;
    values[PAGE_WIDTH] = 5760;
    values[PAGE_HEIGHT] = 1920;
    values[MARGIN_TOP] = values[MARGIN_BOTTOM] = values[MARGIN_LEFT] = values[MARGIN_RIGHT] = 0;
    if (edit_format_sections(&editor, 0, 0, 0, MARGIN_SETTINGS, values) != EDIT_DONE) return 0;
    for (number = 0; number < 1600; ++number) words[number] = number % 5 == 4 ? ' ' : 'n';
    words[1600] = 0;
    return insert_note(&editor, &cursor, 40, NULL, words) == EDIT_DONE &&
        insert_note(&editor, &cursor, 80, "AB", " short annotation") == EDIT_DONE;
}

/* Exercises the supplied samples, including edits in the distant note text and scratch-file restarts. */
int main(int count, char **arguments) {
    static Document document;
    const char *problem = NULL;
    int okay = 1, mode, turn;
    const int rules = count == 2 && !strcmp(arguments[1], "--rules");
    if (count != 2 || !store_open(64) || !formats_open() ||
        (rules ? !make_rules_document(&document) : !document_open(&document, arguments[1], &problem))) {
        puts(problem ? problem : "can't start"); return 2;
    }
    if (!rules) { editor_begin(&editor, &document); styles_load(&editor, arguments[1]); }
    printer_begin("ep");
    random_state = 29;
    for (mode = 0; mode < 3 && okay; ++mode) {
        const int unit = mode == 2 ? 1 : mode == 1 ? 144 : 0;
        Sheets *sheets;
        KeptSheets kept;
        memset(&kept, 0, sizeof kept);
        if (rules) {
            int32_t values[MOST_SECTION_VALUES];
            int value;
            for (value = 0; value < MOST_SECTION_VALUES; ++value) values[value] = SECTION_MIXED;
            values[SECTION_COLUMNS] = mode == 1 ? 2 : 1;
            values[SECTION_END_NOTES] = mode == 2;
            okay = edit_format_sections(&editor, 0, 0, 0, SECTION_SETTINGS, values) == EDIT_DONE;
        }
        if (mode == 2 && (printer_choose("pdf.epf") || printer_breaks(1))) { okay = 0; break; }
        okay = check_notes(unit);
        sheets = unit ? sheets_begin_paper(&editor.document, unit) : sheets_begin(&editor.document);
        for (turn = 0; turn < 12 && okay; ++turn) {
            uint32_t cursor = random_place(turn % 2 ? editor.document.main_end : 0,
                turn % 2 ? editor.document.length - editor.document.main_end : editor.document.main_end);
            uint32_t from, behind;
            edit_cursor_moved(&editor);
            edit_letter(&editor, &cursor, 'a');
            if (edit_changes(&editor, &from, &behind)) sheets_edited(sheets, from, behind);
            okay = compare(sheets, unit);
            if (okay && turn % 3 == 2) {
                edit_undo(&editor, &cursor);
                if (edit_changes(&editor, &from, &behind)) sheets_edited(sheets, from, behind);
                okay = compare(sheets, unit);
            }
            if (unit && okay) {
                Sheets *restored;
                sheets_keep(sheets, &kept);
                restored = sheets_begin_kept(&editor.document, unit, &kept);
                okay = compare(restored, unit);
                sheets_free(restored);
            }
        }
        sheets_free(sheets);
    }
    printer_end();
    editor_free(&editor);
    clipping_free();
    styles_close(); formats_close(); store_close();
    if (okay) puts("same");
    return !okay;
}
