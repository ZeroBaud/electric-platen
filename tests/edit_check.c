/* Random edits in two documents that are open at once, with pasting between them. Every few steps the
 * documents must be sound; at the end all is undone, redone and undone again.
 * edit_check FILE FILE [SEED [PAGES [full]]]
 * With "full" the disk is expected to be full now and then: an edit may be refused, but must then change nothing. */
#include "../src/codepage.h"
#include "../src/edit.h"
#include "../src/entries.h"
#include "../src/insert.h"
#include "../src/memory.h"
#include "../src/search.h"
#include "../src/settings.h"
#include "../src/store.h"
#include "../src/style_files.h"
#include "../src/word_file.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { STEPS = 20000 };
static uint32_t random_state;
static Editor editors[2];
static uint32_t cursors[2];
static int disk_is_full, refusals;
static const char *inserted_file;

/* Returns a repeatable random number below the limit. */
static uint32_t random_below(uint32_t limit) {
    random_state = random_state * 1664525u + 1013904223u;
    return limit ? (random_state >> 8) % limit : 0;
}

/* Mixes one number into the document checksum. */
static uint32_t mixed_in(uint32_t sum, uint32_t number) { return (sum ^ number) * 16777619u; }

/* A checksum of the text, the formats by their bytes, and the links. */
static uint32_t document_sum(const Document *document, int with_bookmarks) {
    TextReader reader;
    uint32_t sum = 2166136261u, place;
    size_t number;
    reader_begin(&reader, document, 0);
    for (place = 0; place < document->length; ++place) {
        const int byte = text_byte(&reader, place);
        sum = mixed_in(mixed_in(sum, (uint32_t)byte), letter_format_at(&reader, place, NULL));
        if (byte == LETTER_LF || byte == LETTER_BREAK) sum = mixed_in(sum, paragraph_format_at(&reader, place, NULL));
    }
    for (number = 0; number < document->link_count; ++number) {
        const Link *link = document->links + number;
        if (link->kind <= BOOKMARK_END && !with_bookmarks) continue;
        sum = mixed_in(mixed_in(sum, link->place), link->kind);
        sum = mixed_in(mixed_in(sum, link->name), link->value);
    }
    return mixed_in(mixed_in(mixed_in(mixed_in(sum, document->last_paragraph_format), document->last_mark_format), document->final_section), document->shown_sheet);
}

/* Adds the length of one piece and rejects empty pieces. */
static int count_length(void *context, const Piece *piece) {
    *(uint32_t *)context += piece->length;
    return piece->length != 0;
}

/* Checks what must always be true. */
static const char *check(const Document *document, uint32_t cursor) {
    uint32_t length = 0, last = 0, first_note = document->length;
    size_t number, numbers = 0, notes = 0;
    TextReader reader;
    if (!pieces_between(document, 0, document->length, count_length, &length) || length != document->length) return "pieces don't add up";
    if (cursor > document->length) return "cursor outside text";
    reader_begin(&reader, document, 0);
    if (cursor && text_byte(&reader, cursor - 1) == LETTER_CR && text_byte(&reader, cursor) == LETTER_LF) return "cursor inside a mark";
    for (number = 0; number < document->link_count; ++number) {
        const Link *link = document->links + number;
        if (link->place < last || link->place > document->length) return "link out of order or outside";
        last = link->place;
        if (link->kind == NOTE_NUMBER) { ++numbers; if (notes) return "footnote number inside a footnote"; }
        if (link->kind == NOTE_TEXT) {
            if (!notes++) first_note = link->place;
            if (!starts_paragraph(&reader, link->place)) return "footnote doesn't start a paragraph";
        }
        if (link->kind == SECTION_END && (!link->place || text_byte(&reader, link->place - 1) != LETTER_BREAK)) return "section without a break";
    }
    if (numbers != notes) return "footnote counts differ";
    if (first_note != document->main_end) return "footnotes begin elsewhere";
    return store_failed() && !disk_is_full ? "disk error" : NULL;
}

/* A place where the cursor may stand. */
static uint32_t random_place(const Document *document) {
    uint32_t place = random_below(document->length + 1);
    TextReader reader;
    reader_begin(&reader, document, place);
    if (place && text_byte(&reader, place) == LETTER_LF && text_byte(&reader, place - 1) == LETTER_CR) --place;
    return place;
}

/* A stretch near the cursor. */
static void random_stretch(const Editor *editor, uint32_t cursor, uint32_t *from, uint32_t *to) {
    *from = cursor;
    *to = random_place(&editor->document);
    if (*to < *from) { *from = *to; *to = cursor; }
    if (*to - *from > 400) *to = *from;
}

/* Sets one random property and checks that nothing else changed. */
static const char *random_format(Editor *editor, uint32_t cursor) {
    const int letters = random_below(3) != 0;
    const int count = letters ? (int)LETTER_PROPERTIES : (int)PARAGRAPH_PROPERTIES;
    const int property = (int)random_below((uint32_t)count);
    int values[MOST_PROPERTIES], before[MOST_PROPERTIES], after[MOST_PROPERTIES], number, result;
    uint32_t from, to;
    random_stretch(editor, cursor, &from, &to);
    for (number = 0; number < MOST_PROPERTIES; ++number) values[number] = MIXED;
    if (letters) values[property] = property == SIZE_HALF_POINTS ? 1 + (int)random_below(255) :
        property == RAISED_HALF_POINTS ? (int)random_below(256) - 128 : (int)random_below(2);
    else values[property] = property >= INDENT_LEFT && property <= SPACE_AFTER ? 300 * (int)random_below(5) : 1; /* Few different ones, as below. */
    if (letters) edit_letter_values(editor, from, to, before); else edit_paragraph_values(editor, from, to, before);
    result = letters ? edit_format_letters(editor, cursor, from, to, values) : edit_format_paragraphs(editor, cursor, from, to, values);
    if (result == EDIT_STYLED) return NULL;
    if (result < 0) return "formatting refused";
    if (letters) edit_letter_values(editor, from, to, after); else edit_paragraph_values(editor, from, to, after);
    if (letters && property == CAPITALS) before[SMALL_CAPITALS] = after[SMALL_CAPITALS];
    if (letters && property == SMALL_CAPITALS) before[CAPITALS] = after[CAPITALS];
    if (after[property] != values[property]) return "formatting not applied";
    for (number = 0; number < count; ++number) if (number != property && before[number] != after[number]) return "formatting changed something else";
    return NULL;
}

/* Changes a tab stop, borders, a position or a header, and checks that a refusal changes nothing. */
static int random_extra(Editor *editor, uint32_t cursor, uint32_t from, uint32_t to) {
    static const uint8_t counts[] = {0, BORDER_VALUES, POSITION_VALUES, HEADER_VALUES, TAB_VALUES};
    static const uint8_t limits[][BORDER_VALUES] = {{0}, {3, 4, 2, 2, 2, 2, 101, 8, 8}, {200, 3, 200, 2, 200, 200}, {3, 2, 2, 2, 200, 2}, {3, 200, 200, 4, 4}};
    FormatChange changes[2];
    const int kind = 1 + (int)random_below(4), count = kind == CHANGE_TAB ? 2 : 1, most = 1 + (int)random_below(2);
    int number, value;
    for (number = 0; number < count; ++number) {
        changes[number].kind = kind;
        for (value = 0; value < MOST_PROPERTIES; ++value) {
            /* Few different ones: the shared table of formats has 60,000 bytes. */
            const int limit = value < counts[kind] ? limits[kind][value] : 0;
            changes[number].values[value] = MIXED;
            if (limit && random_below(4) < (uint32_t)most) changes[number].values[value] = limit == 200 ? 720 * (1 + (int)random_below(4)) : (int)random_below(limit < 4 ? (uint32_t)limit : 4);
        }
        if (kind == CHANGE_TAB) {
            if (changes[number].values[TAB_ACTION] == MIXED) changes[number].values[TAB_ACTION] = TAB_SET;
            if (changes[number].values[TAB_PLACE] == MIXED) changes[number].values[TAB_PLACE] = 720;
        }
    }
    if (kind == CHANGE_HEADER) return edit_header_footer(editor, cursor, from, to, changes[0].values);
    return edit_change_paragraphs(editor, cursor, from, to, changes, count);
}

/* Changes a margin or another setting of the sections. */
static int random_section(Editor *editor, uint32_t cursor, uint32_t from, uint32_t to) {
    const int is_margin = (int)random_below(2), property = (int)random_below(is_margin ? MARGIN_VALUES : SECTION_VALUES);
    int32_t values[MOST_SECTION_VALUES], after[MOST_SECTION_VALUES];
    int value, result;
    for (value = 0; value < MOST_SECTION_VALUES; ++value) values[value] = SECTION_MIXED;
    values[property] = is_margin ? (property == MARGIN_MIRROR ? (int32_t)random_below(2) : property >= PAGE_WIDTH ? 9000 + (int32_t)random_below(9000) : (int32_t)random_below(3000)) :
        property == SECTION_GAP || property == SECTION_LINE_DISTANCE ? (int32_t)random_below(1500) : (int32_t)random_below(5);
    result = edit_format_sections(editor, cursor, from, to, is_margin, values);
    if (result < 0) return result;
    edit_section_values(editor, from, to, is_margin, after);
    if (property != MARGIN_RIGHT && after[property] != values[property]) { puts("section setting not applied"); return EDIT_WRONG_LETTER; }
    return result;
}

/* Attaches the built-in style sheet, applies a style, or changes one. Applying must show what the style says. */
static const char *random_style(Editor *editor, uint32_t cursor) {
    static const uint8_t codes[] = {30, 88, 89, 90, 31, 32, 33, 1};
    const int code = codes[random_below(sizeof codes)], action = (int)random_below(3);
    const Style *style;
    Style changed;
    uint32_t from, to;
    int values[MOST_PROPERTIES], result;
    if (!editor->document.shown_sheet || !random_below(8)) return styles_attach_normal(editor, cursor) ? "attaching ran out of room" : NULL;
    if (!action) {
        const char *problem = style_at_cursor(editor, cursor, code, &changed);
        if (problem) return strstr(problem, "resolved") ? NULL : "taking a style ran out of room"; /* A style that this sheet hasn't got. */
        style = style_find(styles_sheet(editor->document.shown_sheet), code);
        strcpy(changed.key, style->key);
        return style_put(editor, cursor, &changed) ? "changing a style ran out of room" : NULL;
    }
    random_stretch(editor, cursor, &from, &to);
    result = edit_apply_style(editor, cursor, from, to, code);
    if (result == EDIT_NO_ROOM) return "applying ran out of room";
    if (result != EDIT_DONE || code == 1) return NULL;
    style = style_find(styles_sheet(editor->document.shown_sheet), code);
    if (edit_paragraph_style(editor, from) != code) return "the style wasn't applied";
    edit_paragraph_values(editor, from, from, values);
    {
        size_t length;
        const uint8_t *bytes = format_bytes(PARAGRAPH_FORMATS, style->layout, &length);
        if (values[INDENT_LEFT] != paragraph_property(bytes, length, INDENT_LEFT) || values[ALIGNMENT] != paragraph_property(bytes, length, ALIGNMENT)) return "the style doesn't show";
    }
    return NULL;
}

/* One of the two. What a paragraph or section has already can make them impossible. */
static const char *random_layout(Editor *editor, uint32_t cursor) {
    const uint32_t before = document_sum(&editor->document, 1);
    uint32_t from, to;
    int result;
    random_stretch(editor, cursor, &from, &to);
    result = random_below(3) ? random_extra(editor, cursor, from, to) : random_section(editor, cursor, from, to);
    if (result == EDIT_NO_ROOM) return "layout ran out of room";
    if (result <= 0 && document_sum(&editor->document, 1) != before) return "a refused layout changed the document";
    return result == EDIT_WRONG_LETTER || result == EDIT_BLOCKED ? "layout went wrong" : NULL;
}

/* Cuts, copies and pastes, also from the other document. */
static const char *random_clip(Editor *editor, uint32_t *cursor) {
    const unsigned action = random_below(6);
    uint32_t from, to, sum;
    int result;
    random_stretch(editor, *cursor, &from, &to);
    if (action == 0) result = edit_copy(editor, from, to);
    else if (action == 1) result = edit_letter_over(editor, cursor, from, to, 'x');
    else if (action == 2) result = edit_enter_over(editor, cursor, from, to);
    else if (action < 5) result = edit_paste(editor, cursor, from, to);
    else {
        sum = document_sum(&editor->document, 0);
        result = edit_cut(editor, cursor, from, to);
        if (result == EDIT_DONE) {
            if (edit_paste(editor, cursor, *cursor, *cursor) != EDIT_DONE) return "pasting back refused";
            if (document_sum(&editor->document, 0) != sum) return "cut and paste changed the document";
        }
    }
    return result == EDIT_NO_ROOM ? "clipping ran out of room" : NULL;
}

/* Inserts a break, a note, a bookmark, a file or a picture, or goes to the other end of a note. */
static const char *random_insert(Editor *editor, uint32_t *cursor) {
    static const char *const names[] = {"One", "TWO", "three", "one"};
    const uint32_t before = document_sum(&editor->document, 1);
    const char *problem = NULL, *name = names[random_below(4)];
    const unsigned action = random_below(9);
    uint32_t from, to, place;
    Bookmark *list;
    int result, count, number;
    random_stretch(editor, *cursor, &from, &to);
    switch (action) {
    case 0: case 1: result = insert_break(editor, cursor, from, to, (int)random_below(6)); break;
    case 2: case 3:
        place = *cursor;
        result = insert_note(editor, cursor, place, action == 2 ? NULL : "LC", action == 2 ? " " : ", 1/2/2026 ");
        if (result != EDIT_DONE) break;
        if (note_around(editor, *cursor) != (action == 2 ? IN_FOOTNOTE : IN_ANNOTATION)) return "the cursor isn't in the new note";
        from = *cursor;
        /* Raised letters that follow count as part of an annotation's mark. */
        if (!note_other_end(editor, &from) || from <= place || from > place + (action == 2 ? 1 : 1 + LONGEST_ANNOTATION_MARK)) return "the note's number wasn't found";
        if (!note_other_end(editor, &from) || from > *cursor || !note_around(editor, from)) return "the note's text wasn't found";
        break;
    case 4: case 5:
        result = bookmark_set(editor, *cursor, from, to, name);
        if (result != EDIT_DONE) break;
        count = bookmark_list(editor, &list);
        for (number = 0; number < count && !same_bookmark(list[number].name, name); ++number) {}
        if (count < 0) return "listing bookmarks ran out of room";
        if (number == count || list[number].from != from || list[number].to != to) problem = "the bookmark isn't there";
        for (++number; number < count; ++number) if (same_bookmark(list[number].name, name)) problem = "two bookmarks have one name";
        memory_free(list);
        return problem;
    case 6: result = bookmark_delete(editor, *cursor, name); break;
    case 7:
        result = insert_picture(editor, cursor, from, to, "PICS\\A.PCX", "PCX", 1440 + (int32_t)random_below(3) * 77, 720, &problem);
        break;
    default:
        if (random_below(6)) return NULL; /* The documents must not grow too long. */
        result = insert_file(editor, cursor, from, to, inserted_file, &problem);
        if (result == EDIT_WRONG_LETTER && document_sum(&editor->document, 1) == before) return NULL; /* Of another code page. */
    }
    if (result == EDIT_NO_ROOM) return "inserting ran out of room";
    if (result != EDIT_DONE && document_sum(&editor->document, 1) != before) return "a refused insertion changed the document";
    return result < 0 && result != EDIT_BLOCKED ? "insertion went wrong" : NULL;
}

/* Deletes a row of letters where a bookmark or footnote number is near, forwards or backwards. */
static int delete_near_link(Editor *editor, uint32_t *cursor) {
    const Document *document = &editor->document;
    const int forwards = (int)random_below(2);
    unsigned steps = disk_is_full ? 1 : 2 + random_below(12), number;
    int result = EDIT_DONE;
    if (!document->link_count) return EDIT_NOTHING;
    *cursor = document->links[random_below((uint32_t)document->link_count)].place;
    for (number = random_below(6); number; --number) if (forwards ? *cursor > 0 : *cursor < document->length) *cursor += forwards ? -1 : 1;
    if (*cursor > document->length) *cursor = document->length;
    if (*cursor && check(document, *cursor)) --*cursor; /* Not inside a mark. */
    edit_cursor_moved(editor);
    for (; steps && result == EDIT_DONE; --steps) result = forwards ? edit_delete(editor, cursor) : edit_backspace(editor, cursor);
    return result;
}

/* Marks words or headings, or makes a list. Making the same list again must change nothing. */
static const char *random_list(Editor *editor, uint32_t *cursor) {
    static const char *const words[] = {"Apple", "apple", "Pear: green", "Zoo; big", "banana"};
    const uint32_t before = document_sum(&editor->document, 1);
    const unsigned action = random_below(8);
    const int kind = (int)random_below(2);
    const char *problem = NULL;
    uint32_t from, to, moved, made;
    ListLook look;
    Pages pages;
    int result, has_list;
    random_stretch(editor, *cursor, &from, &to);
    if (action == 0) { /* A mark typed by hand, which may be empty or never end. */
        static const char *const typed[] = {".i.;", ".i.: ;", ".c.;", ".c.::;", ".i.\"open", ".c.\"", ".i.a:;", ".i..i.b;"};
        const char *letter = typed[random_below(8)];
        int values[MOST_PROPERTIES], number;
        for (number = 0; number < MOST_PROPERTIES; ++number) values[number] = MIXED;
        values[HIDDEN] = 1;
        from = *cursor;
        for (result = EDIT_DONE; *letter && result == EDIT_DONE; ++letter) result = edit_letter(editor, cursor, (uint32_t)*letter);
        if (result == EDIT_DONE && *cursor > from) result = edit_format_letters(editor, *cursor, from, *cursor, values);
        return result == EDIT_NO_ROOM ? "a typed mark ran out of room" : NULL;
    }
    if (action < 3) result = mark_index_entry(editor, cursor, from, words[random_below(5)], random_below(2) ? "" : words[random_below(5)], &moved, &problem);
    else if (action < 6) result = set_heading_level(editor, cursor, from, to, (int)random_below(5), &problem);
    else {
        look.numbers = (int)random_below(4);
        look.indent = 144 * (int)random_below(3); /* Few different ones, as above. */
        look.capitals = (int)random_below(2);
        look.at_end = (int)random_below(2);
        if (kind == LIST_INDEX && look.numbers == NUMBERS_NONE) look.numbers = NUMBERS_COMMA;
        memset(&pages, 0, sizeof pages);
        pages_begin(&pages, &editor->document);
        result = make_list(editor, cursor, kind, &look, &pages);
        if (result == EDIT_DONE && !disk_is_full) {
            made = document_sum(&editor->document, 0);
            if (!marked_entries(editor, kind, &has_list) || !has_list) problem = "the list isn't found again";
            else if (make_list(editor, cursor, kind, &look, &pages) != EDIT_DONE) problem = "the list can't be made again";
            else if (made != document_sum(&editor->document, 0)) problem = "the list isn't the same the second time";
        }
        pages_free(&pages);
        if (problem) return problem;
    }
    if (result == EDIT_NO_ROOM) return document_sum(&editor->document, 1) != before ? "a refused list changed the document" : "a list ran out of room";
    if (result != EDIT_DONE && document_sum(&editor->document, 1) != before) return "a refused mark changed the document";
    return result < 0 && result != EDIT_BLOCKED && result != EDIT_WRONG_LETTER ? "marking went wrong" : NULL;
}

/* The whole text, for a plain search to compare with. */
static uint8_t *whole_text(const Document *document) {
    uint8_t *bytes = malloc(document->length + 1);
    TextReader reader;
    uint32_t place;
    reader_begin(&reader, document, 0);
    for (place = 0; place < document->length; ++place) bytes[place] = (uint8_t)text_byte(&reader, place);
    return bytes;
}

/* 1 if a match starts here, found the plain way. The text to find is ASCII. */
static int plain_match(const Search *search, const uint8_t *text, uint32_t length, uint32_t place) {
    const uint32_t end = place + (uint32_t)search->wanted.length;
    int number;
    if (end > length) return 0;
    for (number = 0; number < search->wanted.length; ++number) {
        int here = text[place + (uint32_t)number], there = search->wanted.letters[number];
        if (!search->match_case && here >= 'A' && here <= 'Z') here += 32;
        if (!search->match_case && there >= 'A' && there <= 'Z') there += 32;
        if (here != there) return 0;
    }
    return !search->whole_word || ((!place || !(search->kinds[text[place - 1]] & 2)) && (end == length || !(search->kinds[text[end]] & 2)));
}

/* Compares one search with the plain way of doing it. `*near` is where the last one found something: the next starts there
   or beside it. */
static const char *check_find(Search *search, const Document *document, const uint8_t *text, uint32_t *near) {
    const uint32_t length = document->length;
    const uint32_t beside = *near + random_below(3), start = *near != NO_ROOM && beside && beside <= length ? beside - 1 : random_place(document);
    uint32_t found = 0, number, expected = NO_ROOM;
    int wrapped = 0, is_found;
    search->up = (int)random_below(2);
    is_found = search_find(search, document, start, &found, &wrapped);
    for (number = 0; number < length && expected == NO_ROOM; ++number) {
        const uint32_t place = search->up ? (start + length - 1 - number) % length : (start + number) % length;
        if (plain_match(search, text, length, place)) expected = place;
    }
    if (is_found != (expected != NO_ROOM)) return is_found ? "found what isn't there" : "didn't find what is there";
    *near = random_below(4) ? expected : NO_ROOM;
    if (!is_found) return NULL;
    if (found != expected) return "found another place than the nearest";
    return wrapped != (search->up ? found >= start : found < start) ? "wrong about going round" : NULL;
}

/* Replaces all of something that is in the text, and compares with the plain way. */
static const char *random_search(Editor *editor, uint32_t *cursor) {
    static const char *const others[] = {"", "x", "the longer replacement", "AN"};
    static Search search;
    const Document *document = &editor->document;
    static const char touching[] = "-to--to--to-";
    const char *problem = NULL, *other = others[random_below(4)];
    const int touches = !random_below(3);
    uint32_t before, length, from = random_place(document), near = NO_ROOM;
    uint8_t *text, *expected, *changed;
    uint32_t place, used = 0;
    long count = 0, result;
    int number;
    if (touches) { /* Matches that touch are judged by what stood there before. */
        *cursor = from;
        for (number = 0; touching[number]; ++number) {
            result = edit_letter(editor, cursor, (uint32_t)touching[number]);
            if (result == EDIT_NO_ROOM) return "a typed mark ran out of room";
            if (result != EDIT_DONE) return NULL;
        }
        from = *cursor - 4;
    }
    before = document_sum(document, 1);
    length = document->length;
    text = whole_text(document);
    memset(&search, 0, sizeof search);
    search.match_case = (int)random_below(2);
    search.whole_word = (int)random_below(2);
    for (number = 0; number < (touches ? 4 : 2 + (int)random_below(4)) && from + (uint32_t)number < length; ++number) {
        const uint8_t byte = text[from + (uint32_t)number];
        if (byte < 32 || byte > 126) break;
        search.wanted.letters[search.wanted.length++] = byte;
    }
    if (search.wanted.length < 2) { free(text); return NULL; }
    for (number = 0; other[number]; ++number) search.replacement.letters[search.replacement.length++] = (uint8_t)other[number];
    for (number = 0; number < 12 && !problem; ++number) problem = check_find(&search, document, text, &near);
    expected = malloc((size_t)length * 12 + 32);
    for (place = 0; place < length;) {
        if (!plain_match(&search, text, length, place)) { expected[used++] = text[place++]; continue; }
        memcpy(expected + used, other, strlen(other));
        used += (uint32_t)strlen(other);
        place += (uint32_t)search.wanted.length;
        ++count;
    }
    result = problem ? count : search_replace_all(&search, editor, cursor);
    if (result == EDIT_NO_ROOM) problem = document_sum(document, 1) != before ? "a refused replacement changed the document" : "replacing ran out of room";
    else if (!problem && result != count) problem = "replaced another number of matches";
    else if (!problem) {
        changed = whole_text(document);
        if (document->length != used || memcmp(changed, expected, used)) problem = "replacing all gave another text";
        free(changed);
    }
    free(text);
    free(expected);
    return problem;
}

static const char *random_step(void) {
    const int which = (int)random_below(2);
    Editor *editor = &editors[which];
    uint32_t *cursor = &cursors[which];
    const unsigned action = random_below(100);
    int result = EDIT_DONE;
    if (action < 1) result = delete_near_link(editor, cursor);
    else if (action < 58) result = edit_letter(editor, cursor, action < 3 ? letter_from_byte((uint8_t)(128 + random_below(128)), editor->document.code_page) : 32 + random_below(95));
    else if (action < 66) result = edit_backspace(editor, cursor);
    else if (action < 74) result = edit_delete(editor, cursor);
    else if (action < 78) result = edit_enter(editor, cursor);
    else if (action < 84) result = edit_undo(editor, cursor);
    else if (action < 88) result = edit_redo(editor, cursor);
    else if (action < 91) return random_format(editor, *cursor);
    else if (action < 96) return random_clip(editor, cursor);
    else if (action < 97 && random_below(4) == 1) return random_insert(editor, cursor);
    else if (action < 97 && random_below(4) == 2) return random_list(editor, cursor);
    else if (action < 97 && !random_below(4)) return random_search(editor, cursor);
    else if (action < 97 && !random_below(4)) return random_below(9) ? random_layout(editor, *cursor) : random_style(editor, *cursor);
    else { *cursor = random_place(&editor->document); edit_cursor_moved(editor); }
    return result == EDIT_NO_ROOM ? "edit ran out of room" : result < 0 && result != EDIT_BLOCKED ? "unexpected refusal" : NULL;
}

/* One step on a full disk. */
static const char *refused_step(void) {
    uint32_t sums[2];
    const char *problem;
    int which;
    for (which = 0; which < 2; ++which) sums[which] = document_sum(&editors[which].document, 1);
    problem = random_step();
    if (!problem || !(strstr(problem, "room") || strstr(problem, "refused"))) return problem;
    ++refusals;
    if (strstr(problem, "pasting back") || strstr(problem, "typed mark")) return NULL; /* What came before it went well. */
    for (which = 0; which < 2; ++which) if (sums[which] != document_sum(&editors[which].document, 1)) return "a refused edit changed the document";
    return NULL;
}

/* Undoes everything, redoes everything and undoes it again. */
static const char *round_trip(int which, uint32_t original) {
    Editor *editor = &editors[which];
    const uint32_t edited = document_sum(&editor->document, 1);
    const int was_at_end = editor->redo == NO_CHANGE;
    const char *problem = NULL;
    int pass, result, steps = 0;
    for (pass = 0; pass < 2 && !problem; ++pass) {
        while ((result = edit_undo(editor, &cursors[which])) == EDIT_DONE)
            if (++steps % 16 == 0 && (problem = check(&editor->document, cursors[which])) != NULL) return problem;
        if (result != EDIT_NOTHING) return "undo refused";
        if (document_sum(&editor->document, 1) != original) return "undo did not restore the original";
        if (edit_unsaved(editor)) return "the original counts as changed";
        if (pass) break;
        while (edit_redo(editor, &cursors[which]) == EDIT_DONE) {}
        if (was_at_end && document_sum(&editor->document, 1) != edited) return "redo did not bring the edits back";
    }
    return problem;
}

/* Runs the requested document check and returns failure on an error. */
int main(int count, char **arguments) {
    const char *problem = NULL;
    uint32_t sums[2];
    int which, step;
    if (count < 3) return 2;
    random_state = count > 3 ? (uint32_t)strtoul(arguments[3], NULL, 10) * 7919u + 1u : 1u;
    disk_is_full = count > 5;
    inserted_file = arguments[2];
    setenv("XDG_CONFIG_HOME", "/nowhere", 1); /* Never the user's own Normal style sheet. */
    settings_begin("");
    if (!store_open(count > 4 ? (size_t)atoi(arguments[4]) : 8) || !formats_open()) return 2;
    for (which = 0; which < 2; ++which) {
        Document document;
        if (!word_open(&document, arguments[1 + which], &problem)) { puts(problem); return 2; }
        editor_begin(&editors[which], &document);
        sums[which] = document_sum(&document, 1);
        problem = check(&editors[which].document, 0);
        if (problem) { printf("%s at the start\n", problem); return 1; }
    }
    for (step = 0; step < (disk_is_full ? STEPS / 5 : STEPS) && !problem; ++step) {
        problem = disk_is_full ? refused_step() : random_step();
        if (!problem && step % 20 == 0) for (which = 0; which < 2 && !problem; ++which) problem = check(&editors[which].document, cursors[which]);
    }
    if (problem) printf("step %d: ", step);
    for (which = 0; which < 2 && !problem && !disk_is_full; ++which) problem = round_trip(which, sums[which]);
    for (which = 0; which < 2; ++which) editor_free(&editors[which]);
    clipping_free();
    settings_end();
    styles_close();
    formats_close();
    store_close();
    if (!problem && memory_in_use()) problem = "memory was not freed";
    if (!problem && disk_is_full && !refusals) problem = "the disk was never full";
    puts(problem ? problem : "same");
    return problem != NULL;
}
