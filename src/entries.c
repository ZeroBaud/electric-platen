/* Finds the marks for an index and a table of contents, and makes them. */
#include "codepage.h"
#include "entry_parts.h"
#include "insert.h"
#include "store.h"
#include "utf8.h"
#include <string.h>

enum { INTRODUCER = 3 /* Letters in .i. and .c. */, SPECIAL_MARK_BYTE = 3, SPECIAL_MARK = 0x40 };

const char *const list_markers[2][2] = {{".Begin Index.", ".End Index."}, {".Begin Table C.", ".End Table C."}};

/* ---- New text ---- */

void text_begin(NewText *text) { memset(text, 0, sizeof *text); }

/* Writes out what is waiting. All of it must lie side by side. */
static void write_out(NewText *text) {
    uint32_t place;
    if (!text->used || text->has_failed) return;
    place = store_add(text->bytes, text->used);
    if (text->length == text->used) text->place = place;
    if (place == NO_ROOM || place != text->place + text->length - text->used) text->has_failed = 1;
    text->used = 0;
}

void text_add(NewText *text, uint8_t byte) {
    text->bytes[text->used++] = byte;
    ++text->length;
    text->sum = text->sum * 31 + byte;
    if (text->used == sizeof text->bytes) write_out(text);
}

void text_add_all(NewText *text, const char *bytes) { while (*bytes) text_add(text, (uint8_t)*bytes++); }

int text_finish(NewText *text) {
    write_out(text);
    return !text->has_failed;
}

/* ---- Reading marks ---- */

/* 1 if the letter at a place is hidden text. */
int is_hidden_at(TextReader *reader, uint32_t place) {
    size_t length;
    const uint8_t *bytes;
    if (place >= reader->document->length) return 0;
    bytes = format_bytes(LETTER_FORMATS, letter_format_at(reader, place, NULL), &length);
    return letter_property(bytes, length, HIDDEN) != 0;
}

/* 1 if the text of a paragraph, or its part before a column break, ends at a place. */
static int is_text_end(TextReader *reader, uint32_t place) {
    const int byte = text_byte(reader, place);
    return byte < 0 || byte == LETTER_BREAK || byte == LETTER_COLUMN_BREAK || (byte == LETTER_CR && text_byte(reader, place + 1) == LETTER_LF);
}

/* Adds a letter to the words. Spaces before and behind them don't count. */
static void add_letter(EntryWords *words, int byte) {
    if (byte == LETTER_TAB || byte == LETTER_NEW_LINE) byte = ' ';
    if (byte < ' ') return; /* A note's number or another field. */
    if (byte == ' ') { words->spaces += words->has_letters; return; }
    words->has_letters = 1;
    if (words->text && words->level < DEEPEST_ENTRY) {
        for (; words->spaces; --words->spaces) text_add(words->text, ' ');
        text_add(words->text, (uint8_t)byte);
    }
    words->spaces = 0;
}

/* Ends a level of an entry. */
static void end_level(EntryWords *words, int kind) {
    if (words->level < DEEPEST_ENTRY) {
        if (words->has_letters) words->levels = words->level + 1;
        if (words->text && kind == LIST_INDEX) text_add(words->text, 0);
        ++words->level;
    }
    words->has_letters = 0;
    words->spaces = 0;
}

/* 1 if a hidden .i. or .c. begins at a place. */
static int has_introducer(TextReader *reader, uint32_t place, int kind) {
    int byte, part;
    if (text_byte(reader, place) != '.') return 0;
    byte = text_byte(reader, place + 1);
    if ((byte | 0x20) != (kind == LIST_INDEX ? 'i' : 'c') || text_byte(reader, place + 2) != '.') return 0;
    for (part = 0; part < INTRODUCER; ++part) if (!is_hidden_at(reader, place + (uint32_t)part)) return 0;
    return 1;
}

/* An index entry inside a heading gives the heading only the words that people see. Moves the place behind it. */
static void add_seen_words(TextReader *reader, uint32_t *place, uint32_t end, EntryWords *words) {
    for (; *place < end; ++*place) if (!is_hidden_at(reader, *place)) add_letter(words, text_byte(reader, *place));
}

int read_entry(TextReader *reader, uint32_t place, int kind, NewText *text, Entry *entry) {
    EntryWords words;
    int is_quoted = 0, was_quoted = 0;
    if (!has_introducer(reader, place, kind)) return 0;
    memset(&words, 0, sizeof words);
    words.text = text;
    entry->place = place;
    entry->depth = 0;
    place += INTRODUCER;
    if (kind == LIST_CONTENTS)
        for (; text_byte(reader, place) == ':' || text_byte(reader, place) == ' '; ++place)
            if (text_byte(reader, place) == ':' && entry->depth < DEEPEST_ENTRY - 1) ++entry->depth;
    while (!is_text_end(reader, place)) {
        const int byte = text_byte(reader, place);
        Entry inside;
        if (is_quoted) {
            if (byte == '"') is_quoted = 0; else add_letter(&words, byte);
        } else if (byte == ';') { ++place; break; }
        else if (byte == '"' && !was_quoted && !words.has_letters) is_quoted = was_quoted = 1;
        else if (byte == ':' && kind == LIST_INDEX) {
            end_level(&words, kind);
            was_quoted = 0;
        } else if (byte == '.' && kind == LIST_CONTENTS && read_entry(reader, place, LIST_INDEX, NULL, &inside)) {
            add_seen_words(reader, &place, inside.end, &words);
            continue;
        } else add_letter(&words, byte);
        ++place;
    }
    end_level(&words, kind);
    entry->end = place;
    entry->levels = words.levels;
    return 1;
}

/* Finds the next hidden dot from a place on, or returns 0. Text that isn't hidden isn't even read. */
static int next_hidden_dot(TextReader *reader, uint32_t *place, uint32_t end) {
    while (*place < end) {
        uint32_t until;
        size_t length;
        const unsigned format = letter_format_at(reader, *place, &until);
        const uint8_t *bytes = format_bytes(LETTER_FORMATS, format, &length);
        if (until <= *place) until = *place + 1;
        if (until > end) until = end;
        if (!letter_property(bytes, length, HIDDEN)) { *place = until; continue; }
        while (*place < until) {
            unsigned count, number;
            const uint8_t *run = text_run(reader, *place, &count);
            if (!run) return 0;
            for (number = 0; number < count && *place < until; ++number, ++*place) if (run[number] == '.') return 1;
        }
    }
    return 0;
}

/* ---- Finished lists ---- */

/* 1 if a paragraph that starts at a place has just these words. */
static int is_marker(TextReader *reader, uint32_t place, const char *words) {
    if (!starts_paragraph(reader, place)) return 0;
    for (; *words; ++words, ++place) if (text_byte(reader, place) != (uint8_t)*words) return 0;
    return is_text_end(reader, place) && text_byte(reader, place) != LETTER_BREAK && text_byte(reader, place) != LETTER_COLUMN_BREAK;
}

/* Finds the finished lists of both kinds. */
static void find_lists(TextReader *reader, ListPlace *lists) {
    const uint32_t end = reader->document->length;
    int has_start[2] = {0, 0}, kind;
    uint32_t place = 0;
    memset(lists, 0, 2 * sizeof *lists);
    for (; next_hidden_dot(reader, &place, end); ++place)
        for (kind = 0; kind < 2; ++kind) {
            ListPlace *list = lists + kind;
            if (list->is_there) continue;
            if (is_marker(reader, place, list_markers[kind][0])) { /* The last one before an end: an older one lost its own. */
                has_start[kind] = 1;
                list->from = place;
            } else if (has_start[kind] && is_marker(reader, place, list_markers[kind][1])) {
                list->is_there = 1;
                list->last_end = paragraph_end(reader, place);
                list->to = paragraph_next(reader, place);
            }
        }
}

void walk_entries(EntryWalk *walk, const Document *document, int kind) {
    memset(walk, 0, sizeof *walk);
    reader_begin(&walk->reader, document, 0);
    find_lists(&walk->reader, walk->lists);
    walk->kind = kind;
}

int next_entry(EntryWalk *walk, NewText *text, Entry *entry) {
    while (next_hidden_dot(&walk->reader, &walk->place, walk->reader.document->length)) {
        int kind, is_in_list = 0;
        for (kind = 0; kind < 2; ++kind) {
            const ListPlace *list = walk->lists + kind;
            if (!list->is_there || walk->place < list->from || walk->place >= list->to) continue;
            walk->place = list->to;
            is_in_list = 1;
        }
        if (is_in_list) continue;
        if (!read_entry(&walk->reader, walk->place, walk->kind, NULL, entry)) { ++walk->place; continue; }
        /* The words are only taken once it is known that there are some, so that an empty mark leaves nothing behind. */
        if (entry->levels && text) read_entry(&walk->reader, entry->place, walk->kind, text, entry);
        walk->place = entry->end;
        if (entry->levels) return 1;
    }
    return 0;
}

uint32_t marked_entries(const Editor *editor, int kind, int *has_list) {
    EntryWalk walk;
    Entry entry;
    uint32_t count = 0;
    walk_entries(&walk, &editor->document, kind);
    while (next_entry(&walk, NULL, &entry)) ++count;
    if (has_list) *has_list = walk.lists[kind].is_there;
    return count;
}

/* ---- Words ---- */

/* 1 if a letter can be part of a word. */
static int is_in_word(TextReader *reader, uint32_t place) {
    const int byte = text_byte(reader, place);
    const uint32_t letter = byte < 0 ? 0 : letter_from_byte((uint8_t)byte, reader->document->code_page);
    return letter >= 0xC0 || (letter >= '0' && letter <= '9') || (letter >= 'a' && letter <= 'z') || (letter >= 'A' && letter <= 'Z') ||
        letter == '-' || letter == '\'';
}

void words_at_cursor(const Editor *editor, uint32_t from, uint32_t to, char *text, size_t room) {
    TextReader reader;
    size_t length = 0, words_end = 0;
    int letters;
    reader_begin(&reader, &editor->document, from);
    if (from == to) {
        while (from && is_in_word(&reader, from - 1)) --from;
        while (is_in_word(&reader, to)) ++to;
    }
    for (letters = 0; from < to && letters < LONGEST_WORDS && length + 4 < room; ++from) {
        const int byte = text_byte(&reader, from);
        if (byte < 0 || byte == LETTER_BREAK || (byte == LETTER_CR && text_byte(&reader, from + 1) == LETTER_LF)) break;
        if (byte < ' ' || is_hidden_at(&reader, from)) continue;
        ++letters;
        if (byte == ' ' && !length) continue;
        length += put_letter(text + length, letter_from_byte((uint8_t)byte, editor->document.code_page));
        if (byte != ' ') words_end = length;
    }
    text[words_end] = 0;
}

static const char quote_problem[] = "Words with a \" can't also hold a : or ; or begin with it.";

/* Adds words to a mark, in quotation marks if a ; or : would end them. Returns what is wrong with them, or NULL. */
static const char *add_words(uint8_t *mark, size_t *length, const uint8_t *words, size_t count) {
    size_t number;
    int needs_quotes, has_quote = 0;
    if (!count) return "Type the words first.";
    needs_quotes = words[0] == '"';
    for (number = 0; number < count; ++number) {
        if (words[number] < ' ') return "The words can't hold a tab, a break or a field.";
        if (words[number] == ';' || words[number] == ':') needs_quotes = 1;
        if (words[number] == '"') has_quote = 1;
    }
    if (needs_quotes && has_quote) return quote_problem;
    if (needs_quotes) mark[(*length)++] = '"';
    memcpy(mark + *length, words, count);
    *length += count;
    if (needs_quotes) mark[(*length)++] = '"';
    return NULL;
}

/* ---- Marking ---- */

/* The first mark for the table of contents in the paragraph that starts at a place. */
static int heading_in(TextReader *reader, uint32_t start, Entry *heading) {
    const uint32_t end = paragraph_end(reader, start);
    uint32_t place = start;
    for (; next_hidden_dot(reader, &place, end); ++place) if (read_entry(reader, place, LIST_CONTENTS, NULL, heading)) return 1;
    return 0;
}

/* The format of the text at a place, but hidden and not standing for a number. -1 without memory. */
static int hidden_format(const Editor *editor, uint32_t place) {
    const Document *document = &editor->document;
    TextReader reader;
    uint8_t bytes[255];
    const uint8_t *stored;
    size_t length;
    int values[MOST_PROPERTIES], number, format;
    reader_begin(&reader, document, place);
    stored = format_bytes(LETTER_FORMATS, place < document->length ? letter_format_at(&reader, place, NULL) : document->last_mark_format, &length);
    memcpy(bytes, stored, length);
    if (length > SPECIAL_MARK_BYTE) bytes[SPECIAL_MARK_BYTE] &= (uint8_t)~SPECIAL_MARK;
    format = format_number(LETTER_FORMATS, bytes, length);
    if (format < 0) return -1;
    for (number = 0; number < MOST_PROPERTIES; ++number) values[number] = MIXED;
    values[HIDDEN] = 1;
    return letters_changed(editor, place, (unsigned)format, values);
}

/* Puts hidden letters at a place, or takes a stretch away if there are none. `*steps` counts the changes, which become one
   undo step. */
static int change_marks(Editor *editor, uint32_t cursor, uint32_t from, uint32_t to, const uint8_t *bytes, size_t length, int *steps) {
    Replacement edit;
    int format = 0, result;
    if (length) format = hidden_format(editor, from);
    if (format < 0) return EDIT_NO_ROOM;
    begin_replacement(&editor->document, &edit, from, to);
    if (!make_piece(&edit.before, bytes, length, (unsigned)format, 0)) return EDIT_NO_ROOM;
    edit.inserted = (uint32_t)length;
    result = replace_with_notes(editor, &cursor, &edit, SINGLE_STEP, NULL);
    if (result == EDIT_DONE && (*steps)++) join_last_change(editor);
    return result;
}

int mark_index_entry(Editor *editor, uint32_t *cursor, uint32_t from, const char *words, const char *under, uint32_t *moved, const char **problem) {
    enum { ROOM = 184 };
    const Document *document = &editor->document;
    uint8_t mark[2 * ROOM + 12], bytes[ROOM];
    size_t length = INTRODUCER;
    TextReader reader;
    Entry heading;
    int count, steps = 0, result;
    *moved = 0;
    *problem = note_around(editor, from) ? "Mark the words in the text, not in a footnote." : NULL;
    if (*problem) return EDIT_BLOCKED;
    memcpy(mark, ".i.", INTRODUCER);
    count = to_code_page(document, under, bytes, sizeof bytes);
    if (count > 0) {
        *problem = add_words(mark, &length, bytes, (size_t)count);
        mark[length++] = ':';
    }
    if (count >= 0 && !*problem) {
        count = to_code_page(document, words, bytes, sizeof bytes);
        if (count >= 0) *problem = add_words(mark, &length, bytes, (size_t)count);
        mark[length++] = ';';
    }
    if (count < 0) *problem = "The words have a letter that this document's code page hasn't got.";
    if (*problem) return EDIT_BLOCKED;
    /* Inside a heading's own mark Word would take the ; for the end of the heading. */
    reader_begin(&reader, document, from);
    if (heading_in(&reader, paragraph_start(&reader, from), &heading) && heading.place < from && from < heading.end) from = heading.place;
    result = change_marks(editor, *cursor, from, from, mark, length, &steps);
    if (result != EDIT_DONE) return result;
    *moved = (uint32_t)length;
    *cursor += *moved;
    set_step_cursor(editor, *cursor);
    return EDIT_DONE;
}

int heading_level(const Editor *editor, uint32_t place) {
    TextReader reader;
    Entry heading;
    reader_begin(&reader, &editor->document, place);
    return heading_in(&reader, paragraph_start(&reader, place), &heading) ? (int)heading.depth + 1 : 0;
}

/* Takes the hidden letters of a heading's mark away. Words that people see stay, and so do index entries among them. */
static int remove_heading(Editor *editor, uint32_t cursor, const Entry *heading, int *steps) {
    uint32_t place = heading->place, end = heading->end;
    int result = EDIT_DONE;
    while (place < end && result == EDIT_DONE) {
        TextReader reader;
        Entry inside;
        uint32_t until = place;
        reader_begin(&reader, &editor->document, place);
        if (place > heading->place && read_entry(&reader, place, LIST_INDEX, NULL, &inside)) { place = inside.end; continue; }
        while (until < end && is_hidden_at(&reader, until) &&
               !(until > heading->place && text_byte(&reader, until) == '.' && read_entry(&reader, until, LIST_INDEX, NULL, &inside))) ++until;
        if (until == place) { ++place; continue; }
        result = change_marks(editor, cursor, place, until, NULL, 0, steps);
        end -= until - place;
    }
    return result;
}

/* Marks a paragraph without a heading's mark as one, if it has words. */
static int add_heading(Editor *editor, uint32_t cursor, uint32_t start, int level, int *steps, const char **problem) {
    uint8_t mark[INTRODUCER + DEEPEST_ENTRY + 1];
    size_t length = INTRODUCER;
    TextReader reader;
    Entry entry;
    uint32_t place;
    int has_words = 0, has_quote = 0, needs_quotes = 0, is_first = 1, result = EDIT_DONE;
    reader_begin(&reader, &editor->document, start);
    while (read_entry(&reader, start, LIST_INDEX, NULL, &entry)) start = entry.end;
    for (place = start; !is_text_end(&reader, place) || text_byte(&reader, place) == LETTER_COLUMN_BREAK; ++place) {
        const int byte = text_byte(&reader, place);
        if (byte < ' ' || is_hidden_at(&reader, place)) continue;
        if (byte != ' ') has_words = 1;
        if (byte == '"') has_quote = 1;
        if (byte == ';' || byte == ':' || (byte == '"' && is_first)) needs_quotes = 1;
        is_first = 0;
    }
    if (!has_words) return EDIT_DONE;
    if (needs_quotes && has_quote) { *problem = quote_problem; return EDIT_BLOCKED; }
    memcpy(mark, ".c.", INTRODUCER);
    while (--level > 0) mark[length++] = ':';
    if (needs_quotes) {
        mark[length++] = '"';
        result = change_marks(editor, cursor, place, place, mark + length - 1, 1, steps);
    }
    return result == EDIT_DONE ? change_marks(editor, cursor, start, start, mark, length, steps) : result;
}

/* Gives one paragraph its level. */
static int mark_paragraph(Editor *editor, uint32_t cursor, uint32_t start, int level, int *steps, const char **problem) {
    int result = EDIT_DONE;
    while (result == EDIT_DONE) {
        TextReader reader;
        Entry heading;
        reader_begin(&reader, &editor->document, start);
        if (!heading_in(&reader, start, &heading)) break;
        result = remove_heading(editor, cursor, &heading, steps);
    }
    return result == EDIT_DONE && level ? add_heading(editor, cursor, start, level, steps, problem) : result;
}

int set_heading_level(Editor *editor, uint32_t *cursor, uint32_t from, uint32_t to, int level, const char **problem) {
    const Document *document = &editor->document;
    const int is_selected = from < to;
    TextReader reader;
    uint32_t start, last, home, offset;
    int steps = 0, result = EDIT_DONE;
    *problem = note_around(editor, to) ? "A footnote can't be a heading." : NULL;
    if (*problem) return EDIT_BLOCKED;
    reader_begin(&reader, document, from);
    start = paragraph_start(&reader, from);
    last = paragraph_start(&reader, to);
    if (last > start && last == to) last = paragraph_start(&reader, last - 1); /* Only its beginning was reached. */
    home = paragraph_start(&reader, *cursor);
    offset = *cursor - home;
    for (;;) {
        const uint32_t old_length = document->length;
        uint32_t added;
        result = mark_paragraph(editor, *cursor, start, level, &steps, problem);
        if (result != EDIT_DONE) break;
        added = document->length - old_length;
        if (start < home) home += added;
        else if (start == home && !is_selected && document->length > old_length) offset += added;
        if (start == last) break;
        last += added;
        reader_begin(&reader, document, start);
        start = paragraph_next(&reader, start);
    }
    if (result != EDIT_DONE) {
        if (steps) take_back_step(editor, &start);
        return result;
    }
    if (!steps) return EDIT_NOTHING;
    reader_begin(&reader, document, home);
    last = paragraph_end(&reader, home);
    *cursor = home + offset < last ? home + offset : last;
    set_step_cursor(editor, *cursor);
    return EDIT_DONE;
}
