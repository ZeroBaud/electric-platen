/* What the Insert menu puts into a document: breaks, notes, bookmarks, files and pictures. */
#include "insert.h"
#include "codepage.h"
#include "edit_parts.h"
#include "memory.h"
#include "picture_file.h"
#include "store.h"
#include "text_file.h"
#include "utf8.h"
#include <string.h>

enum { FOOTNOTE_NUMBER = 5, ANNOTATION_NUMBER = 4, SPECIAL_MARK_BYTE = 3, SPECIAL_MARK = 0x40, NUMBER_RAISED = 6 /* Half points. */ };

/* ---- Small helpers ---- */

/* A stretch of new text as a piece. Returns 0 without room. */
int make_piece(Piece *piece, const void *bytes, size_t length, unsigned letters, unsigned paragraphs) {
    memset(piece, 0, sizeof *piece);
    if (!length) return 1;
    piece->place = store_add(bytes, length);
    piece->length = (uint32_t)length;
    piece->letters = (uint16_t)letters;
    piece->paragraphs = (uint16_t)paragraphs;
    piece->source = SCRATCH;
    return piece->place != NO_ROOM;
}

/* Stores pieces as a list, without the empty ones, which this takes out. Returns 0 without room. */
static int store_list(Piece *pieces, size_t count, StoredList *list) {
    size_t number, kept = 0;
    for (number = 0; number < count; ++number) if (pieces[number].length) pieces[kept++] = pieces[number];
    list->count = (uint32_t)kept;
    list->place = kept ? store_add(pieces, kept * sizeof *pieces) : 0;
    return list->place != NO_ROOM;
}

/* Turns UTF-8 into the document's code page. Returns the length, or -1 if a letter is missing there or it is too long. */
int to_code_page(const Document *document, const char *text, uint8_t *bytes, size_t room) {
    size_t length = 0;
    while (*text) {
        size_t size;
        const uint32_t letter = letter_at(text, strlen(text), 0, &size);
        const int byte = byte_from_letter(letter, document->code_page);
        text += size;
        if (byte < 0 || length == room) return -1;
        bytes[length++] = (uint8_t)byte;
    }
    return (int)length;
}

/* ---- Breaks ---- */

/* Gives the section that a place is in now its look, as part of the last step. */
static int start_section(Editor *editor, uint32_t place, const uint8_t *section) {
    const Document *document = &editor->document;
    const size_t ending = find_section_end(document, place);
    const int number = format_number(SECTION_FORMATS, section, section_shorten(section));
    LinkChange wanted;
    Link link;
    if (number < 0) return EDIT_NO_ROOM;
    memset(&wanted, 0, sizeof wanted);
    wanted.from = place;
    wanted.first = ending;
    wanted.final_section = document->final_section;
    if (ending < document->link_count) {
        link = document->links[ending];
        link.value = (uint16_t)number;
        wanted.links = &link;
        wanted.removed = wanted.added = 1;
    } else wanted.final_section = (uint16_t)(number + 1);
    return change_links(editor, place, &wanted, SECTION_STEP, 1);
}

/* The number of the format that the section around a place has; `section` gets its settings. -1 without memory. */
static int section_format(const Document *document, uint32_t place, uint8_t *section) {
    const size_t ending = section_of(document, place);
    read_section(document, ending, section);
    if (ending < document->link_count) return document->links[ending].value;
    if (document->final_section) return document->final_section - 1;
    return format_number(SECTION_FORMATS, section, section_shorten(section));
}

/* Puts a page, column or section break in the place of the selection. */
int insert_break(Editor *editor, uint32_t *cursor, uint32_t from, uint32_t to, int kind) {
    static const uint8_t starts[] = {0, 0, 2, 0, 4, 3}; /* As Word counts them, by BREAK_. */
    const int is_section = kind >= BREAK_NEXT_PAGE, format = typed_format(editor, from, to);
    const uint8_t letter = kind == BREAK_COLUMN ? LETTER_COLUMN_BREAK : LETTER_BREAK;
    uint8_t section[SECTION_SIZE];
    TextReader reader;
    Replacement edit;
    int result, first = 0;
    if (note_around(editor, from) || crosses_note(&editor->document, from, to)) return EDIT_BLOCKED;
    if (is_section) first = section_format(&editor->document, to, section);
    if (format < 0 || first < 0) return EDIT_NO_ROOM;
    reader_begin(&reader, &editor->document, to);
    begin_replacement(&editor->document, &edit, from, to);
    if (!make_piece(&edit.before, &letter, 1, (unsigned)format, format_of_paragraph(&reader, to))) return EDIT_NO_ROOM;
    edit.inserted = 1;
    edit.is_split = kind != BREAK_COLUMN;
    if (is_section) { /* Both halves keep the section's look; only the second starts in the way chosen. */
        Link link;
        memset(&link, 0, sizeof link);
        link.place = 1;
        link.kind = SECTION_END;
        link.value = (uint16_t)first;
        if (!store_links(&link, 1, &edit.links)) return EDIT_NO_ROOM;
        section_follow(section, starts[kind]);
    }
    result = replace_with_notes(editor, cursor, &edit, SINGLE_STEP, NULL);
    if (result == EDIT_DONE && is_section) {
        result = start_section(editor, *cursor, section);
        if (result != EDIT_DONE) {
            edit_undo(editor, cursor);
            editor->redo = NO_CHANGE;
            return result;
        }
    }
    if (result == EDIT_DONE) editor->typing_format = format;
    return result;
}

/* ---- Footnotes and annotations ---- */

/* The number of the link where the note around a place begins, or the number of links. */
static size_t note_link(const Document *document, uint32_t place) {
    size_t number = first_link_from(document, place + 1);
    while (number) if (document->links[--number].kind == NOTE_TEXT) return number;
    return document->link_count;
}

int note_around(const Editor *editor, uint32_t place) {
    const Document *document = &editor->document;
    const size_t link = note_link(document, place);
    TextReader reader;
    if (link == document->link_count) return NOT_IN_NOTE;
    reader_begin(&reader, document, document->links[link].place);
    return text_byte(&reader, document->links[link].place) == ANNOTATION_NUMBER ? IN_ANNOTATION : IN_FOOTNOTE;
}

/* The place behind a note's number and the mark that may follow it. */
static uint32_t behind_mark(const Document *document, uint32_t number) {
    TextReader reader;
    uint32_t end = number + 1;
    reader_begin(&reader, document, number);
    if (text_byte(&reader, number) != ANNOTATION_NUMBER) return end;
    while (end <= number + LONGEST_ANNOTATION_MARK && end < document->length) {
        const int byte = text_byte(&reader, end);
        if (byte < ' ' || !in_annotation_mark(&reader, end)) break;
        ++end;
    }
    return end;
}

/* How many notes' numbers, or texts, stand before a link. */
static size_t notes_before_link(const Document *document, size_t link, int kind) {
    size_t number, count = 0;
    for (number = 0; number < link; ++number) count += document->links[number].kind == kind;
    return count;
}

/* The link of a kind with some order. */
static size_t nth_link(const Document *document, int kind, size_t ordinal) {
    size_t number;
    for (number = 0; number < document->link_count; ++number)
        if (document->links[number].kind == kind && !ordinal--) break;
    return number;
}

int note_number_at(const Editor *editor, uint32_t place) {
    const Document *document = &editor->document;
    size_t link = first_link_from(document, place > LONGEST_ANNOTATION_MARK ? place - LONGEST_ANNOTATION_MARK - 1 : 0);
    for (; link < document->link_count && document->links[link].place <= place; ++link) {
        const int kind = document->links[link].kind;
        if ((kind == NOTE_NUMBER || kind == NOTE_TEXT) && place < behind_mark(document, document->links[link].place)) return 1;
    }
    return 0;
}

int note_other_end(const Editor *editor, uint32_t *cursor) {
    const Document *document = &editor->document;
    size_t link = note_link(document, *cursor), other;
    if (link < document->link_count) {
        other = nth_link(document, NOTE_NUMBER, notes_before_link(document, link, NOTE_TEXT));
        if (other == document->link_count) return 0;
        *cursor = behind_mark(document, document->links[other].place);
        return 1;
    }
    link = first_link_from(document, *cursor > LONGEST_ANNOTATION_MARK ? *cursor - LONGEST_ANNOTATION_MARK - 1 : 0);
    for (; link < document->link_count && document->links[link].place <= *cursor; ++link) {
        const uint32_t number = document->links[link].place;
        TextReader reader;
        if (document->links[link].kind != NOTE_NUMBER ||
            (*cursor != number && *cursor != number + 1 && *cursor != behind_mark(document, number))) continue;
        other = nth_link(document, NOTE_TEXT, notes_before_link(document, link, NOTE_NUMBER));
        if (other == document->link_count) return 0;
        *cursor = behind_mark(document, document->links[other].place);
        reader_begin(&reader, document, *cursor);
        if (text_byte(&reader, *cursor) == ' ') ++*cursor;
        return 1;
    }
    return 0;
}

/* The formats that a new note needs. */
typedef struct { int number, mark, note_number, note_mark, text; } NoteFormats;

/* The same letters, but marked as standing for a number. -1 without memory. */
static int with_special_mark(int format) {
    uint8_t bytes[255];
    size_t length;
    const uint8_t *stored;
    if (format < 0) return -1;
    stored = format_bytes(LETTER_FORMATS, (unsigned)format, &length);
    memcpy(bytes, stored, length);
    if (length <= SPECIAL_MARK_BYTE) return -1; /* Can't be: raised letters have more. */
    bytes[SPECIAL_MARK_BYTE] |= SPECIAL_MARK;
    return format_number(LETTER_FORMATS, bytes, length);
}

/* Works out the formats. The number looks like the text around it, but raised. The note has that text's font and size, but
   not its bold or underline. */
static int note_formats(const Editor *editor, uint32_t place, NoteFormats *formats) {
    const int around = typed_format(editor, place, place);
    int values[MOST_PROPERTIES], number;
    FormatChange plain;
    const uint8_t *bytes;
    size_t length;
    if (around < 0) return 0;
    for (number = 0; number < MOST_PROPERTIES; ++number) values[number] = MIXED;
    values[RAISED_HALF_POINTS] = NUMBER_RAISED;
    formats->mark = letters_changed(editor, place, (unsigned)around, values);
    formats->number = with_special_mark(formats->mark);
    if (formats->number < 0) return 0;
    bytes = format_bytes(LETTER_FORMATS, (unsigned)formats->mark, &length);
    plain.kind = CHANGE_VALUES;
    memcpy(plain.values, values, sizeof values);
    plain.values[RAISED_HALF_POINTS] = MIXED;
    plain.values[FONT_NUMBER] = letter_property(bytes, length, FONT_NUMBER);
    plain.values[SIZE_HALF_POINTS] = letter_property(bytes, length, SIZE_HALF_POINTS);
    number = change_number(LETTER_FORMATS, 0, &plain);
    formats->text = number < 0 ? -1 : format_changed(LETTER_FORMATS, 0, (unsigned)number, NULL);
    plain.values[RAISED_HALF_POINTS] = NUMBER_RAISED;
    number = change_number(LETTER_FORMATS, 0, &plain);
    formats->note_mark = number < 0 ? -1 : format_changed(LETTER_FORMATS, 0, (unsigned)number, NULL);
    formats->note_number = with_special_mark(formats->note_mark);
    return formats->text >= 0 && formats->note_number >= 0;
}

/* Prepares a note's text as something to paste. Returns 0 without room. */
static int make_note(Clipping *note, uint8_t letter, const uint8_t *mark, size_t mark_length, const char *stamp, const NoteFormats *formats) {
    Piece pieces[3];
    Link link;
    memset(note, 0, sizeof *note);
    memset(&link, 0, sizeof link);
    link.kind = NOTE_TEXT;
    note->note_length = 1 + (uint32_t)mark_length + (uint32_t)strlen(stamp);
    note->note_mark_format = (uint16_t)formats->text;
    return make_piece(pieces, &letter, 1, (unsigned)formats->note_number, 0) &&
        make_piece(pieces + 1, mark, mark_length, (unsigned)formats->note_mark, 0) &&
        make_piece(pieces + 2, stamp, strlen(stamp), (unsigned)formats->text, 0) &&
        store_list(pieces, 3, &note->note_pieces) && store_links(&link, 1, &note->note_links);
}

int insert_note(Editor *editor, uint32_t *cursor, uint32_t place, const char *mark, const char *stamp) {
    const Document *document = &editor->document;
    const uint8_t letter = mark ? ANNOTATION_NUMBER : FOOTNOTE_NUMBER;
    uint8_t bytes[LONGEST_ANNOTATION_MARK];
    const int mark_length = mark ? to_code_page(document, mark, bytes, sizeof bytes) : 0;
    const size_t ordinal = notes_before_link(document, first_link_from(document, place), NOTE_NUMBER);
    NoteFormats formats;
    Clipping note;
    Replacement edit;
    Link link;
    int result;
    if (note_around(editor, place)) return EDIT_BLOCKED;
    if (mark_length < 0) return EDIT_WRONG_LETTER;
    if (!note_formats(editor, place, &formats)) return EDIT_NO_ROOM;
    begin_replacement(document, &edit, place, place);
    memset(&link, 0, sizeof link);
    link.kind = NOTE_NUMBER;
    if (!make_piece(&edit.before, &letter, 1, (unsigned)formats.number, 0) ||
        !make_piece(&edit.after, bytes, (size_t)mark_length, (unsigned)formats.mark, 0) ||
        !store_links(&link, 1, &edit.links) || !make_note(&note, letter, bytes, (size_t)mark_length, stamp, &formats)) return EDIT_NO_ROOM;
    edit.inserted = 1 + (uint32_t)mark_length;
    result = replace_with_notes(editor, cursor, &edit, SINGLE_STEP, &note);
    if (result != EDIT_DONE) return result;
    *cursor = note_place(document, ordinal) + note.note_length;
    editor->current.cursor_after = *cursor; /* The record on disk is written anew when it is undone. */
    editor->typing_format = formats.text;
    return EDIT_DONE;
}

/* ---- Bookmarks ---- */

/* 1 if two bookmarks' names are the same but for capitals. */
int same_bookmark(unsigned name, const char *text) {
    size_t length, place;
    const uint8_t *bytes = format_bytes(NAMES, name, &length);
    if (strlen(text) != length) return 0;
    for (place = 0; place < length; ++place) {
        const uint8_t one = bytes[place], other = (uint8_t)text[place];
        if ((one >= 'A' && one <= 'Z' ? one + 32 : one) != (other >= 'A' && other <= 'Z' ? other + 32 : other)) return 0;
    }
    return 1;
}

const char *bookmark_problem(const char *name) {
    size_t place;
    if (!*name) return "Type a name for the bookmark.";
    for (place = 0; name[place]; ++place) {
        const char letter = name[place];
        if ((letter >= 'a' && letter <= 'z') || (letter >= 'A' && letter <= 'Z')) continue;
        if (!place) return "A name starts with a letter.";
        if (!(letter >= '0' && letter <= '9') && letter != '_') return "Use only letters, digits and _ in a name.";
    }
    return place > LONGEST_BOOKMARK_NAME ? "The name is too long." : NULL;
}

/* Puts a bookmark into a list that is in the order of their places. */
static void add_bookmark(Bookmark *list, int count, Bookmark bookmark) {
    while (count && list[count - 1].from > bookmark.from) { list[count] = list[count - 1]; --count; }
    list[count] = bookmark;
}

int bookmark_list(const Editor *editor, Bookmark **list) {
    const Document *document = &editor->document;
    size_t number, other;
    int count = 0;
    *list = NULL;
    for (number = 0; number < document->link_count; ++number) count += document->links[number].kind == BOOKMARK_START;
    if (!count) return 0;
    *list = memory_resize(NULL, (size_t)count * sizeof **list);
    if (!*list) return EDIT_NO_ROOM;
    count = 0;
    for (number = 0; number < document->link_count; ++number) {
        Bookmark bookmark;
        if (document->links[number].kind != BOOKMARK_START) continue;
        bookmark.name = document->links[number].name;
        bookmark.from = bookmark.to = document->links[number].place;
        for (other = 0; other < document->link_count; ++other)
            if (document->links[other].kind == BOOKMARK_END && document->links[other].name == bookmark.name) bookmark.to = document->links[other].place;
        if (bookmark.to < bookmark.from) { /* Word itself wrote a document with the end first. */
            const uint32_t start = bookmark.to;
            bookmark.to = bookmark.from;
            bookmark.from = start;
        }
        add_bookmark(*list, count++, bookmark);
    }
    return count;
}

/* 1 if a link is an end of the bookmark with a name. */
static int is_bookmark_end(const Link *link, const char *name) { return link->kind <= BOOKMARK_END && same_bookmark(link->name, name); }

/* Adds one end behind the links at its place. */
static void put_bookmark_end(Link *links, size_t *count, uint32_t place, int kind, unsigned name) {
    size_t slot = (*count)++;
    while (slot && links[slot - 1].place > place) { links[slot] = links[slot - 1]; --slot; }
    memset(links + slot, 0, sizeof *links);
    links[slot].place = place;
    links[slot].kind = (uint8_t)kind;
    links[slot].name = (uint16_t)name;
}

/* Takes a bookmark away, and puts it at a new place if `is_new`. */
static int replace_bookmark(Editor *editor, uint32_t cursor, const char *name, int is_new, uint32_t from, uint32_t to) {
    const Document *document = &editor->document;
    const int number = is_new ? format_number(NAMES, (const uint8_t *)name, strlen(name)) : 0;
    size_t first = is_new ? first_link_from(document, from) : document->link_count, behind = is_new ? first_link_from(document, to + 1) : 0, link;
    LinkChange wanted;
    Link *links;
    int result;
    if (number < 0) return EDIT_NO_ROOM;
    /* Only the links between the ends that go and those that come are touched. */
    for (link = 0; link < document->link_count; ++link) {
        if (!is_bookmark_end(document->links + link, name)) continue;
        if (link < first) first = link;
        if (link >= behind) behind = link + 1;
    }
    if (first >= behind && !is_new) return EDIT_NOTHING;
    links = memory_resize(NULL, (behind - first + 2) * sizeof *links);
    if (!links) return EDIT_NO_ROOM;
    memset(&wanted, 0, sizeof wanted);
    for (link = first; link < behind; ++link)
        if (!is_bookmark_end(document->links + link, name)) links[wanted.added++] = document->links[link];
    if (is_new) {
        put_bookmark_end(links, &wanted.added, from, BOOKMARK_START, (unsigned)number);
        put_bookmark_end(links, &wanted.added, to, BOOKMARK_END, (unsigned)number);
    }
    wanted.from = is_new ? from : document->links[first].place;
    wanted.first = first;
    wanted.removed = behind - first;
    wanted.links = links;
    wanted.final_section = document->final_section;
    result = change_links(editor, cursor, &wanted, SINGLE_STEP, 0);
    memory_free(links);
    return result;
}

int bookmark_set(Editor *editor, uint32_t cursor, uint32_t from, uint32_t to, const char *name) {
    return replace_bookmark(editor, cursor, name, 1, from, to);
}

int bookmark_delete(Editor *editor, uint32_t cursor, const char *name) { return replace_bookmark(editor, cursor, name, 0, 0, 0); }

/* ---- Files ---- */

static char remark[200];

/* Adds text to the remark for the user, as much as fits. */
static void say(const char *text) {
    const size_t used = strlen(remark), length = strlen(text), room = sizeof remark - 1 - used;
    const size_t count = length < room ? length : room;
    memcpy(remark + used, text, count);
    remark[used + count] = 0;
}

/* A style sheet's name without its folder. */
static const char *sheet_name(const char *path) {
    const char *name = path;
    for (; *path; ++path) if (*path == '\\' || *path == '/' || *path == ':') name = path + 1;
    return name;
}

/* 1 if two file names are the same but for capitals. */
static int same_name(const char *one, const char *other) {
    for (; *one && *other; ++one, ++other)
        if ((*one >= 'a' && *one <= 'z' ? *one - 32 : *one) != (*other >= 'a' && *other <= 'z' ? *other - 32 : *other)) return 0;
    return *one == *other;
}

/* Why a file that was opened can't be put into a document whole, or NULL. */
static const char *why_not_whole(const Document *document) {
    if (document->text_form ? !(document->text_form & TEXT_LOST_LETTERS) : !document->cannot_save) return NULL;
    remark[0] = 0;
    say("This file has parts we can't keep, so it was not inserted:\n");
    say(document->cannot_save ? document->cannot_save : "letters that this code page hasn't got.");
    return remark;
}

/* The mark that the last paragraph of a text needs once more text follows it. Empty if it needs none. */
static int closing_mark(const Editor *source, uint32_t end, Piece *mark) {
    const Document *document = &source->document;
    TextReader reader;
    memset(mark, 0, sizeof *mark);
    reader_begin(&reader, document, end);
    if (end && starts_paragraph(&reader, end)) return 1; /* An empty last paragraph doesn't count. */
    return make_mark(mark, end < document->length ? letter_format_at(&reader, end, NULL) : document->last_mark_format,
                     format_of_paragraph(&reader, end));
}

/* Puts the whole text of another document in the place of a stretch. */
static int insert_document(Editor *editor, uint32_t *cursor, uint32_t from, uint32_t to, const Editor *source) {
    uint32_t start, end;
    Clipping copy;
    Piece mark;
    int result;
    edit_select_all(source, 0, &start, &end);
    result = make_clipping(source, start, end, &copy);
    if (result != EDIT_DONE) return result;
    result = closing_mark(source, end, &mark) ? paste_clipping(editor, cursor, from, to, &copy, &mark) : EDIT_NO_ROOM;
    release_clipping(&copy);
    return result;
}

int insert_file(Editor *editor, uint32_t *cursor, uint32_t from, uint32_t to, const char *path, const char **problem) {
    Document document;
    Editor *source;
    int result = EDIT_BLOCKED;
    *problem = NULL;
    if (note_around(editor, from)) {
        *problem = "A file can't go inside a footnote. Move the cursor to the text first.";
        return EDIT_BLOCKED;
    }
    if (!document_open(&document, path, problem)) return EDIT_BLOCKED;
    source = memory_resize(NULL, sizeof *source);
    if (!source) { document_free(&document); return EDIT_NO_ROOM; }
    editor_begin(source, &document);
    *problem = why_not_whole(&source->document);
    if (!*problem) {
        const char *sheet = sheet_name(source->document.style_sheet);
        result = insert_document(editor, cursor, from, to, source);
        if (result == EDIT_NOTHING) *problem = "The file is empty.";
        if (result == EDIT_DONE && *sheet && !same_name(sheet, "NORMAL.STY") && !same_name(sheet, sheet_name(editor->document.style_sheet))) {
            remark[0] = 0;
            say("The file uses styles from ");
            say(sheet);
            say(". Here they follow this document's styles.");
            *problem = remark;
        }
    }
    editor_free(source);
    memory_free(source);
    return result;
}

/* ---- Pictures ---- */

/* Writes twips as inches with up to three decimals, such as 4.188". Returns the end of the text. */
static char *write_size(char *text, int32_t twips) {
    int32_t thousandths = (twips * 1000 + 720) / 1440, divisor = 100000L;
    int digit;
    if (thousandths < 1) thousandths = 1;
    for (; divisor >= 1000; divisor /= 10) if (thousandths >= divisor || divisor == 1000) *text++ = (char)('0' + thousandths / divisor % 10);
    thousandths %= 1000;
    if (thousandths) *text++ = '.';
    for (digit = 100; thousandths; digit /= 10) {
        *text++ = (char)('0' + thousandths / digit);
        thousandths %= digit;
    }
    *text++ = '"';
    *text++ = ';';
    *text = 0;
    return text;
}

/* What is wrong with a picture's name or size, or NULL. */
static const char *picture_problem(const char *name, const char *kind, int32_t width, int32_t height) {
    const char *letter;
    int number;
    for (letter = name; *letter && *letter != ';' && (uint8_t)*letter >= ' '; ++letter) {}
    if (!*name || *letter) return "Word can't link to a file with a ; in its name. Rename the file first.";
    for (number = 0; picture_kinds[number] && strcmp(picture_kinds[number], kind); ++number) {}
    if (!picture_kinds[number]) return "Choose what kind of picture this is.";
    return width <= 0 || height <= 0 ? "The picture needs a width and a height." : NULL;
}

/* The link's text without its hidden beginning, in the document's code page. Returns its length, or an EDIT_ failure. */
static int picture_text(const Document *document, const char *name, const char *kind, int32_t width, int32_t height, uint8_t *bytes, size_t room) {
    char sizes[32];
    const size_t kind_length = strlen(kind);
    int length;
    write_size(write_size(sizes, width), height);
    length = to_code_page(document, name, bytes, room - sizeof sizes - kind_length);
    if (length < 0) return EDIT_WRONG_LETTER;
    bytes[length++] = ';';
    memcpy(bytes + length, sizes, strlen(sizes));
    length += (int)strlen(sizes);
    memcpy(bytes + length, kind, kind_length);
    return length + (int)kind_length;
}

/* A format that differs from the usual one in a single property, or -1. */
int single_format(int table, int property, int value) {
    FormatChange change;
    int number;
    change.kind = CHANGE_VALUES;
    for (number = 0; number < MOST_PROPERTIES; ++number) change.values[number] = MIXED;
    change.values[property] = value;
    number = change_number(table, 0, &change);
    return number < 0 ? -1 : format_changed(table, 0, (unsigned)number, NULL);
}

int insert_picture(Editor *editor, uint32_t *cursor, uint32_t from, uint32_t to, const char *name, const char *kind,
                   int32_t width, int32_t height, const char **problem) {
    enum { TEXT_ROOM = 320 };
    static const uint8_t introducer[] = {'.', 'G', '.'}; /* Word hides only this. It tells a link from text that looks like one. */
    const Document *document = &editor->document;
    uint8_t *bytes;
    TextReader reader;
    Replacement edit;
    Piece pieces[2];
    int length, hidden, centered, done;
    *problem = note_around(editor, from) ? "A picture can't go inside a footnote. Move the cursor to the text first." :
        picture_problem(name, kind, width, height);
    if (*problem || crosses_note(document, from, to)) return EDIT_BLOCKED;
    bytes = memory_resize(NULL, TEXT_ROOM);
    hidden = single_format(LETTER_FORMATS, HIDDEN, 1);
    centered = single_format(PARAGRAPH_FORMATS, ALIGNMENT, ALIGN_CENTER);
    if (!bytes || hidden < 0 || centered < 0) { memory_free(bytes); return EDIT_NO_ROOM; }
    length = picture_text(document, name, kind, width, height, bytes, TEXT_ROOM);
    done = length > 0 && make_piece(pieces, introducer, sizeof introducer, (unsigned)hidden, 0) && make_piece(pieces + 1, bytes, (size_t)length, 0, 0);
    memory_free(bytes);
    if (length < 0) { *problem = "The picture's name has a letter that this document's code page hasn't got."; return length; }
    if (!done) return EDIT_NO_ROOM;
    begin_replacement(document, &edit, from, to);
    reader_begin(&reader, document, from);
    /* A picture has a paragraph of its own; text around the cursor goes before and after it. */
    if (!starts_paragraph(&reader, from) && !make_mark(&edit.before, mark_format(&reader, to), format_of_paragraph(&reader, to))) return EDIT_NO_ROOM;
    if (!store_list(pieces, 2, &edit.pieces) || !make_mark(&edit.after, 0, (unsigned)centered)) return EDIT_NO_ROOM;
    edit.inserted = edit.before.length + sizeof introducer + (uint32_t)length + edit.after.length;
    edit.is_split = 1;
    return replace_with_notes(editor, cursor, &edit, SINGLE_STEP, NULL);
}
