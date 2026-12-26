/* Makes the index and the table of contents. A list can be longer than memory: its text, its pieces and the entries of an
 * index are in the scratch file, and the index is sorted there, as a chain of records. */
#include "codepage.h"
#include "entry_parts.h"
#include "insert.h"
#include "memory.h"
#include "store.h"
#include <string.h>

#define NO_RECORD 0xFFFFFFFFul

/* ---- Printed page numbers ---- */

/* Goes through a document from its start and tells the number that is printed on a place's page. */
typedef struct {
    Pages *pages;
    size_t link;                /* The next link to look at. */
    unsigned page;              /* The page that `number` is printed on. */
    uint32_t number;
    uint8_t style, later_style; /* A section that starts in the middle of a page numbers the pages from `later_page` on. */
    unsigned later_page;        /* Or 0. */
} PrintedPages;

/* The settings of the section behind a place. */
static void number_settings(const Document *document, uint32_t place, uint32_t *start, uint8_t *style) {
    uint8_t section[SECTION_SIZE];
    read_section(document, section_of(document, place), section);
    *start = (uint32_t)section_setting(section, NUMBER_SETTINGS, NUMBER_START);
    *style = (uint8_t)section_setting(section, NUMBER_SETTINGS, NUMBER_STYLE);
}

static void begin_printed(PrintedPages *printed, Pages *pages) {
    uint32_t start;
    memset(printed, 0, sizeof *printed);
    printed->pages = pages;
    printed->page = 1;
    number_settings(pages->breaker.text.document, 0, &start, &printed->style);
    printed->number = start == SECTION_CONTINUES ? 1 : start;
}

/* The page of the line around a place, counted from 1. `*is_top` tells whether that line is the page's first. */
static unsigned page_of(Pages *pages, uint32_t place, int *is_top) {
    const TextLine line = line_from(&pages->breaker, line_containing(&pages->breaker, place));
    const int first = -rows_above(&line);
    PagePoint point;
    while (!pages->is_settled && pages->reached.place < line.start) pages_count(pages, 100);
    pages_find(pages, &line, first, &point);
    pages_enter_row(pages, &line, first, &point);
    *is_top = !point.used;
    for (place = 0; first + (int)place < 0; ++place) { /* The text may stand on a later page than the blank rows above it. */
        pages_leave_row(pages, &line, first + (int)place, &point);
        pages_enter_row(pages, &line, first + (int)place + 1, &point);
    }
    return point.page;
}

/* Lets the section that began in the middle of a page number the pages, once one of them is reached. */
static void take_later_style(PrintedPages *printed, unsigned page) {
    if (!printed->later_page || page < printed->later_page) return;
    printed->style = printed->later_style;
    printed->later_page = 0;
}

/* Finds what is printed on a place's page. The places asked for must come in order. */
static void printed_page(PrintedPages *printed, uint32_t place, uint32_t *number, uint8_t *style) {
    const Document *document = printed->pages->breaker.text.document;
    unsigned page;
    int is_top;
    for (; printed->link < document->link_count && document->links[printed->link].place <= place; ++printed->link) {
        const Link *link = document->links + printed->link;
        uint32_t start;
        uint8_t section_style;
        if (link->kind != SECTION_END) continue;
        page = page_of(printed->pages, link->place, &is_top);
        take_later_style(printed, page);
        number_settings(document, link->place, &start, &section_style);
        if (is_top) {
            printed->number = start == SECTION_CONTINUES ? printed->number + (page - printed->page) : start;
            printed->page = page;
            printed->style = section_style;
            printed->later_page = 0;
        } else {
            printed->later_style = section_style;
            printed->later_page = page + 1;
        }
    }
    page = page_of(printed->pages, place, &is_top);
    take_later_style(printed, page);
    *number = printed->number + (page - printed->page);
    *style = printed->style;
}

/* Writes a page number in one of Word's styles: 1, I, i, A or a. There must be room for 20 letters. */
static void write_page_number(char *text, uint32_t number, unsigned style) {
    static const struct { uint16_t value; char letters[3]; } numerals[] = {{1000, "m"}, {900, "cm"}, {500, "d"}, {400, "cd"}, {100, "c"},
        {90, "xc"}, {50, "l"}, {40, "xl"}, {10, "x"}, {9, "ix"}, {5, "v"}, {4, "iv"}, {1, "i"}};
    const int is_capital = style == 1 || style == 3;
    size_t length = 0, place;
    *text = 0;
    if ((style == 1 || style == 2) && number > 0 && number < 4000) {
        for (place = 0; place < sizeof numerals / sizeof *numerals; ++place)
            for (; number >= numerals[place].value; number -= numerals[place].value) strcat(text, numerals[place].letters);
        length = strlen(text);
    } else if ((style == 3 || style == 4) && number > 0 && number <= 26 * 10) { /* After z come aa, bb and so on. */
        length = (size_t)((number - 1) / 26) + 1;
        memset(text, (int)('a' + (number - 1) % 26), length);
        text[length] = 0;
    } else {
        char digits[11];
        size_t first = sizeof digits - 1;
        digits[first] = 0;
        do { digits[--first] = (char)('0' + number % 10); number /= 10; } while (number);
        strcpy(text, digits + first);
        return;
    }
    if (is_capital) for (place = 0; place < length; ++place) text[place] = (char)(text[place] - 'a' + 'A');
}

/* ---- The lines of a list ---- */

typedef struct {
    const Editor *editor;
    const ListLook *look;
    int kind, width;                 /* Of the text, in twips. */
    int hidden;                      /* The format of the first and last line. */
    int formats[DEEPEST_ENTRY];      /* Of the lines of each level, or -1 if not needed yet. */
    NewText text;
    uint32_t line_start;
    uint32_t pieces, piece_room, piece_count;
    Piece last;                      /* Not stored yet. */
    int has_failed;
    PrintedPages printed;
} ListMaker;

/* Stores the piece that waits. */
static void store_last_piece(ListMaker *list) {
    if (!list->last.length) return;
    if (list->piece_count == list->piece_room ||
        !store_write(list->pieces + list->piece_count * (uint32_t)sizeof list->last, &list->last, sizeof list->last)) list->has_failed = 1;
    else ++list->piece_count;
}

/* Makes a piece of the text since the last one. */
static void end_piece(ListMaker *list, int letters, int paragraphs) {
    const uint32_t length = list->text.length - list->line_start;
    Piece *last = &list->last;
    if (last->length && last->letters == letters && last->paragraphs == paragraphs) last->length += length;
    else {
        store_last_piece(list);
        memset(last, 0, sizeof *last);
        last->place = list->line_start; /* For now, from the start of the text. */
        last->length = length;
        last->letters = (uint16_t)letters;
        last->paragraphs = (uint16_t)paragraphs;
        last->source = SCRATCH;
    }
    list->line_start = list->text.length;
}

static void end_paragraph(ListMaker *list) {
    text_add(&list->text, LETTER_CR);
    text_add(&list->text, LETTER_LF);
}

/* The first or last line. */
static void add_marker(ListMaker *list, int is_last, int has_mark) {
    text_add_all(&list->text, list_markers[list->kind][is_last]);
    end_piece(list, list->hidden, 0);
    if (!has_mark) return;
    end_paragraph(list);
    end_piece(list, 0, 0);
}

/* The paragraph format of a level's lines, made when it is first needed. As Word does it, lines that are too long go on
   further in, so that entries stand out. */
static int level_format(ListMaker *list, unsigned level) {
    const int hanging = list->kind == LIST_INDEX ? 576 : 1152;
    const int most = list->width - 1440 > hanging ? list->width - 1440 : hanging;
    const int32_t wanted = hanging + (int32_t)level * list->look->indent;
    FormatChange change;
    uint8_t bytes[255];
    int number, length;
    if (list->formats[level] >= 0) return list->formats[level];
    change.kind = CHANGE_VALUES;
    for (number = 0; number < MOST_PROPERTIES; ++number) change.values[number] = MIXED;
    change.values[INDENT_LEFT] = wanted < most ? (int)wanted : most;
    change.values[INDENT_FIRST] = -hanging;
    length = paragraph_change(bytes, 0, &change);
    if (length >= 0 && (list->look->numbers == NUMBERS_RIGHT || list->look->numbers == NUMBERS_DOTTED)) {
        memset(&change, 0, sizeof change);
        change.kind = CHANGE_TAB;
        change.values[TAB_ACTION] = TAB_SET;
        change.values[TAB_PLACE] = change.values[TAB_BEFORE] = list->width;
        change.values[TAB_KIND] = 2;
        change.values[TAB_LEADER] = list->look->numbers == NUMBERS_DOTTED;
        length = paragraph_change(bytes, (size_t)length, &change);
    }
    number = length < 0 ? -1 : format_number(PARAGRAPH_FORMATS, bytes, (size_t)length);
    if (number < 0) list->has_failed = 1;
    else list->formats[level] = number;
    return number < 0 ? 0 : number;
}

static void end_line(ListMaker *list, unsigned level) {
    const int format = level_format(list, level);
    end_paragraph(list);
    end_piece(list, 0, format);
}

/* Adds a page's number to a line, which may have some already. */
static void add_page(ListMaker *list, uint32_t number, unsigned style, int is_first) {
    char text[24];
    if (list->look->numbers == NUMBERS_NONE) return;
    text_add_all(&list->text, !is_first || list->look->numbers == NUMBERS_COMMA ? ", " : "\t");
    write_page_number(text, number, style);
    text_add_all(&list->text, text);
}

/* ---- Contents ---- */

static void make_contents(ListMaker *list) {
    EntryWalk walk;
    Entry entry;
    walk_entries(&walk, &list->editor->document, LIST_CONTENTS);
    while (!list->has_failed && !list->text.has_failed && next_entry(&walk, &list->text, &entry)) {
        uint32_t number;
        uint8_t style;
        printed_page(&list->printed, entry.place, &number, &style);
        add_page(list, number, style, 1);
        end_line(list, entry.depth);
    }
}

/* ---- Index ---- */

/* An index entry in the scratch file. Its words follow, each level with a zero at its end. */
typedef struct { uint32_t next, order, number; uint8_t style, levels; } IndexRecord;

/* Reads a record and then its words, letter by letter. */
typedef struct {
    IndexRecord record;
    uint32_t place;
    unsigned count, used;
    uint8_t bytes[32];
} RecordReader;

/* Returns 0 after a disk error; then the record is as one without words. */
static int open_record(RecordReader *reader, uint32_t place) {
    const int is_read = store_read(SCRATCH, place, &reader->record, sizeof reader->record);
    if (!is_read) {
        memset(&reader->record, 0, sizeof reader->record);
        reader->record.next = NO_RECORD;
    }
    reader->place = place + (uint32_t)sizeof reader->record;
    reader->count = reader->used = 0;
    return is_read;
}

/* The next letter of the words, or 0 at the end of a level. */
static uint8_t next_letter(RecordReader *reader) {
    if (reader->used == reader->count) {
        size_t available;
        const uint8_t *bytes = store_view(SCRATCH, reader->place, &available);
        if (!bytes) return 0;
        reader->count = (unsigned)(available < sizeof reader->bytes ? available : sizeof reader->bytes);
        reader->used = 0;
        memcpy(reader->bytes, bytes, reader->count);
        reader->place += reader->count;
    }
    return reader->bytes[reader->used++];
}

static uint32_t small_letter_of(uint32_t letter) {
    const int is_capital = (letter >= 'A' && letter <= 'Z') || (letter >= 0xC0 && letter <= 0xDE && letter != 0xD7);
    return is_capital ? letter + 32 : letter;
}

/* A letter without its accent, in small letters, for sorting. */
static uint32_t plain_letter(uint32_t letter) {
    static const char plain[] = "aaaaaaaceeeeiiiidnooooo.ouuuuyts"; /* The letters 0xC0 to 0xDF of Latin 1. */
    if (letter >= 'A' && letter <= 'Z') return letter + 32;
    if (letter < 0xC0 || letter > 0xFF || letter == 0xD7 || letter == 0xF7) return letter;
    return (uint8_t)plain[letter == 0xFF ? 0x1D : (letter - 0xC0) % 32];
}

/* Compares the words of one level: without capitals and accents first, and if they are the same, with accents. */
static int compare_level(RecordReader *one, RecordReader *other, int code_page) {
    int by_accents = 0;
    for (;;) {
        const uint8_t first = next_letter(one), second = next_letter(other);
        uint32_t first_letter, second_letter;
        if (!first || !second) return first ? 1 : second ? -1 : by_accents;
        if (first == second) continue;
        first_letter = letter_from_byte(first, code_page);
        second_letter = letter_from_byte(second, code_page);
        if (plain_letter(first_letter) != plain_letter(second_letter)) return plain_letter(first_letter) < plain_letter(second_letter) ? -1 : 1;
        if (by_accents || small_letter_of(first_letter) == small_letter_of(second_letter)) continue;
        by_accents = small_letter_of(first_letter) < small_letter_of(second_letter) ? -1 : 1;
    }
}

/* Compares two records. `*shared` gets how many levels are the same from the start. */
static int compare_records(uint32_t first, uint32_t second, int code_page, unsigned *shared) {
    RecordReader one, other;
    int order = 0;
    open_record(&one, first);
    open_record(&other, second);
    for (*shared = 0; *shared < one.record.levels && *shared < other.record.levels; ++*shared) {
        order = compare_level(&one, &other, code_page);
        if (order) return order;
    }
    return (int)one.record.levels - (int)other.record.levels;
}

/* The record behind another, or NO_RECORD. */
static uint32_t record_behind(uint32_t record) {
    RecordReader reader;
    open_record(&reader, record);
    return reader.record.next;
}

/* Joins two sorted chains. Of equal records those of the first come first. */
static uint32_t merge_chains(ListMaker *list, uint32_t first, uint32_t second) {
    uint32_t start = NO_RECORD, last = NO_RECORD;
    while (first != NO_RECORD || second != NO_RECORD) {
        unsigned shared;
        const int takes_first = second == NO_RECORD ||
            (first != NO_RECORD && compare_records(first, second, list->editor->document.code_page, &shared) <= 0);
        const uint32_t taken = takes_first ? first : second;
        if (last == NO_RECORD) start = taken;
        else if (!store_write(last, &taken, sizeof taken)) { list->has_failed = 1; return NO_RECORD; } /* `next` comes first in a record. */
        last = taken;
        if (first == NO_RECORD || second == NO_RECORD) break; /* The rest hangs together already. */
        if (takes_first) first = record_behind(first); else second = record_behind(second);
    }
    return start;
}

/* Stores all entries with their pages. Returns the sorted chain. */
static uint32_t collect_entries(ListMaker *list) {
    enum { MOST_CHAINS = 32 };
    uint32_t chains[MOST_CHAINS], sorted = NO_RECORD;  /* Number n has 2 to the n records, and all are older than those before it. */
    EntryWalk walk;
    IndexRecord record;
    int number;
    for (number = 0; number < MOST_CHAINS; ++number) chains[number] = NO_RECORD;
    memset(&record, 0, sizeof record);
    record.next = NO_RECORD;
    walk_entries(&walk, &list->editor->document, LIST_INDEX);
    while (!list->has_failed) {
        uint32_t place = store_add(&record, sizeof record);
        NewText words;
        Entry entry;
        text_begin(&words);
        if (place == NO_ROOM) { list->has_failed = 1; break; }
        if (!next_entry(&walk, &words, &entry)) break;
        record.levels = (uint8_t)entry.levels;
        printed_page(&list->printed, entry.place, &record.number, &record.style);
        if (!text_finish(&words) || words.place != place + sizeof record || !store_write(place, &record, sizeof record)) { list->has_failed = 1; break; }
        ++record.order;
        for (number = 0; number < MOST_CHAINS - 1 && chains[number] != NO_RECORD; ++number) {
            place = merge_chains(list, chains[number], place);
            chains[number] = NO_RECORD;
        }
        chains[number] = place;
    }
    for (number = 0; number < MOST_CHAINS && !list->has_failed; ++number) sorted = merge_chains(list, chains[number], sorted);
    return list->has_failed ? NO_RECORD : sorted;
}

/* Writes the words of a level as they stand where it was marked first. All records of that level follow the given one. */
static void add_level_words(ListMaker *list, uint32_t record, unsigned level) {
    const int code_page = list->editor->document.code_page;
    RecordReader reader;
    uint32_t first = record, order, other;
    uint8_t byte;
    unsigned number;
    open_record(&reader, record);
    order = reader.record.order;
    for (other = reader.record.next; other != NO_RECORD; other = reader.record.next) {
        unsigned shared;
        compare_records(record, other, code_page, &shared);
        if (shared <= level) break;
        open_record(&reader, other);
        if (reader.record.order < order) { order = reader.record.order; first = other; }
    }
    open_record(&reader, first);
    for (number = 0; number < level; ++number) while (next_letter(&reader)) {}
    byte = next_letter(&reader);
    if (byte && !level && list->look->capitals) {
        const uint32_t letter = letter_from_byte(byte, code_page);
        const int is_small = (letter >= 'a' && letter <= 'z') || (letter >= 0xE0 && letter <= 0xFE && letter != 0xF7);
        const int capital = is_small ? byte_from_letter(letter - 32, code_page) : -1;
        if (capital >= 0) byte = (uint8_t)capital;
    }
    for (; byte; byte = next_letter(&reader)) text_add(&list->text, byte);
}

/* 1 if a record's page is named already in the line that began with another. */
static int is_page_named(uint32_t first, uint32_t record) {
    RecordReader reader, other;
    char number[24], named[24];
    open_record(&reader, record);
    write_page_number(number, reader.record.number, reader.record.style);
    for (; first != record && first != NO_RECORD; first = other.record.next) {
        open_record(&other, first);
        write_page_number(named, other.record.number, other.record.style);
        if (!strcmp(number, named)) return 1;
    }
    return 0;
}

static void make_index(ListMaker *list) {
    uint32_t record = collect_entries(list), before = NO_RECORD, line_first = NO_RECORD, highest = 0;
    unsigned levels = 0; /* Of the line that isn't ended yet. */
    uint8_t style = 0;
    while (record != NO_RECORD && !list->has_failed && !list->text.has_failed) {
        RecordReader reader;
        unsigned shared = 0;
        open_record(&reader, record);
        if (before != NO_RECORD) compare_records(before, record, list->editor->document.code_page, &shared);
        if (before == NO_RECORD || shared < reader.record.levels || levels != reader.record.levels) { /* A line for each level that is new. */
            for (; shared < reader.record.levels; ++shared) {
                if (levels) end_line(list, levels - 1);
                add_level_words(list, record, shared);
                levels = shared + 1;
            }
            add_page(list, reader.record.number, reader.record.style, 1);
            line_first = record;
            highest = reader.record.number;
            style = reader.record.style;
        } else if (reader.record.style == style && reader.record.number > highest) { /* It can't have been named. */
            add_page(list, reader.record.number, reader.record.style, 0);
            highest = reader.record.number;
        } else if (!is_page_named(line_first, record)) {
            add_page(list, reader.record.number, reader.record.style, 0);
            style = 255; /* Numbers begin anew here, so from now on all must be compared. */
        }
        before = record;
        record = reader.record.next;
    }
    if (levels) end_line(list, levels - 1);
}

/* ---- Putting it into the document ---- */

/* Where a list goes, and what for. */
typedef struct {
    uint32_t from, to;
    int has_mark;     /* 0 if the last line takes over a mark that is there. */
    int width, hidden;
} ListTarget;

/* The width of the text in the section around a place, in twips. */
static int text_width(const Document *document, uint32_t place) {
    uint8_t section[SECTION_SIZE];
    int32_t columns, width;
    read_section(document, section_of(document, place), section);
    columns = section_setting(section, SECTION_SETTINGS, SECTION_COLUMNS);
    if (columns < 1) columns = 1;
    width = section_setting(section, MARGIN_SETTINGS, PAGE_WIDTH) - section_setting(section, MARGIN_SETTINGS, MARGIN_LEFT) -
        section_setting(section, MARGIN_SETTINGS, MARGIN_RIGHT) - section_setting(section, MARGIN_SETTINGS, MARGIN_GUTTER);
    width = (width - (columns - 1) * section_setting(section, SECTION_SETTINGS, SECTION_GAP)) / columns;
    return width < 0 ? 0 : width > LONGEST_MEASUREMENT ? LONGEST_MEASUREMENT : (int)width;
}

/* The pieces' places counted from the start of the text, because it wasn't stored yet. */
static int move_pieces(const ListMaker *list) {
    uint32_t number;
    for (number = 0; number < list->piece_count; ++number) {
        const uint32_t place = list->pieces + number * (uint32_t)sizeof(Piece);
        Piece piece;
        if (!store_read(SCRATCH, place, &piece, sizeof piece)) return 0;
        piece.place += list->text.place;
        if (!store_write(place, &piece, sizeof piece)) return 0;
    }
    return 1;
}

/* Works the whole list out for the document as it is now. Returns 0 without room. */
static int make_lines(ListMaker *list, const Editor *editor, int kind, const ListLook *look, const ListTarget *target, Pages *pages) {
    unsigned level;
    memset(list, 0, sizeof *list);
    list->editor = editor;
    list->kind = kind;
    list->look = look;
    list->width = target->width;
    list->hidden = target->hidden;
    for (level = 0; level < DEEPEST_ENTRY; ++level) list->formats[level] = -1;
    begin_printed(&list->printed, pages);
    list->piece_room = marked_entries(editor, kind, NULL) * (kind == LIST_INDEX ? DEEPEST_ENTRY : 1) + 4;
    list->pieces = store_reserve(list->piece_room * (uint32_t)sizeof(Piece));
    if (list->pieces == NO_ROOM) return 0;
    store_add_together();
    text_begin(&list->text);
    add_marker(list, 0, 1);
    if (kind == LIST_INDEX) make_index(list); else make_contents(list);
    add_marker(list, 1, target->has_mark);
    store_last_piece(list);
    return text_finish(&list->text) && !list->has_failed && move_pieces(list);
}

/* Lets the page count follow the last change. */
static void follow_change(Editor *editor, Pages *pages) {
    uint32_t from, behind;
    if (edit_changes(editor, &from, &behind)) pages_edited(pages, from, behind, 0);
}

/* The end of the main text, before the mark that parts it from the footnotes. */
static uint32_t end_of_text(const Document *document) {
    TextReader reader;
    if (!document_has_notes(document)) return document->length;
    reader_begin(&reader, document, document->main_end);
    return document->main_end ? paragraph_end(&reader, document->main_end - 1) : 0;
}

/* Prepares the place for a list: that of the old one, or a new paragraph. `*steps` counts the changes this took. */
static int prepare_place(Editor *editor, uint32_t cursor, const ListPlace *old, int at_end, ListTarget *target, int *steps) {
    const Document *document = &editor->document;
    TextReader reader;
    uint32_t start, place = cursor;
    int result;
    target->has_mark = 1;
    if (old->is_there) {
        target->from = old->from;
        target->to = old->to;
        /* The very last mark of the text, and the one before the footnotes, stay. */
        if (old->last_end == old->to || (document_has_notes(document) && old->to == document->main_end)) {
            target->has_mark = 0;
            target->to = old->last_end;
        }
        return EDIT_DONE;
    }
    if (at_end || (document_has_notes(document) && cursor >= document->main_end)) {
        place = end_of_text(document);
        result = insert_break(editor, &cursor, place, place, BREAK_NEXT_PAGE);
    } else {
        reader_begin(&reader, document, place);
        start = paragraph_start(&reader, place);
        /* Behind nothing but marks people see the cursor as standing before the paragraph. */
        while (place > start && is_hidden_at(&reader, place - 1)) --place;
        if (place == start) { target->from = target->to = start; return EDIT_DONE; }
        result = edit_enter_over(editor, &cursor, place, place);
    }
    if (result == EDIT_DONE) ++*steps;
    target->from = target->to = cursor;
    return result;
}

/* Puts a list that is worked out in its place. */
static int put_list(Editor *editor, uint32_t cursor, const ListMaker *list, const ListTarget *target, int is_part) {
    Replacement edit;
    int result;
    begin_replacement(&editor->document, &edit, target->from, target->to);
    edit.pieces.place = list->pieces;
    edit.pieces.count = list->piece_count;
    edit.inserted = list->text.length;
    edit.is_split = 1;
    result = replace_with_notes(editor, &cursor, &edit, SINGLE_STEP, NULL);
    if (result == EDIT_DONE && is_part) join_last_change(editor);
    return result;
}

int make_list(Editor *editor, uint32_t *cursor, int kind, const ListLook *look, Pages *pages) {
    enum { MOST_ROUNDS = 5 };
    ListMaker *list = memory_resize(NULL, sizeof *list);
    EntryWalk *walk = memory_resize(NULL, sizeof *walk);
    ListTarget target;
    uint32_t length = 0, sum = 0, undone;
    int round, steps = 0, is_in = 0, result = EDIT_NOTHING;
    if (!list || !walk) { memory_free(list); memory_free(walk); return EDIT_NO_ROOM; }
    if (marked_entries(editor, kind, NULL)) {
        walk_entries(walk, &editor->document, kind);
        result = prepare_place(editor, *cursor, walk->lists + kind, look->at_end, &target, &steps);
        target.hidden = single_format(LETTER_FORMATS, HIDDEN, 1);
        if (result == EDIT_DONE && target.hidden < 0) result = EDIT_NO_ROOM;
    }
    memory_free(walk);
    if (result == EDIT_DONE) target.width = text_width(&editor->document, target.from);
    /* The list itself can move the pages it names, so it is made again until nothing changes. */
    for (round = 0; round < MOST_ROUNDS && result == EDIT_DONE; ++round) {
        follow_change(editor, pages);
        if (!make_lines(list, editor, kind, look, &target, pages)) { result = EDIT_NO_ROOM; break; }
        if (is_in && list->text.length == length && list->text.sum == sum) break;
        if (is_in && !take_back_change(editor)) { result = EDIT_NO_ROOM; break; }
        is_in = 0;
        result = put_list(editor, *cursor, list, &target, steps > 0);
        is_in = result == EDIT_DONE;
        length = list->text.length;
        sum = list->text.sum;
    }
    if (result < 0 && (steps || is_in)) take_back_step(editor, &undone);
    if (result == EDIT_DONE) {
        *cursor = target.from + (uint32_t)strlen(list_markers[kind][0]) + 2; /* Its first line that people see. */
        set_step_cursor(editor, *cursor);
        edit_cursor_moved(editor);
    }
    memory_free(list);
    follow_change(editor, pages);
    return result;
}
