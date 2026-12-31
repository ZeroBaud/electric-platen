/* Text to and from other programs, with a made-up clipboard: letters, line ends, hidden text, looks, undo and refusals.
 * clipboard_check WORD-FILE. Prints "same" if all is right. */
#include "../src/clipboard.h"
#include "../src/memory.h"
#include "../src/properties.h"
#include "../src/screen.h"
#include "../src/store.h"
#include "../src/text_file.h"
#include "../src/view_settings.h"
#include <stdio.h>
#include <string.h>

enum { MOST_UNITS = 400000 };
static uint16_t board[MOST_UNITS + 1]; /* What lies on the clipboard. */
static size_t board_count;
static int is_ours, is_broken, failures;

/* The made-up clipboard. */
uint16_t *screen_clipboard_room(size_t units) { board_count = units; return units <= MOST_UNITS ? board : NULL; }
int screen_clipboard_give(int is_filled) { is_ours = 1; return is_filled; }
int screen_clipboard_is_ours(void) { return is_ours; }
int screen_clipboard_has_text(void) { return board_count > 0; }
uint16_t *screen_clipboard_take(size_t *units) {
    uint16_t *copy = is_broken ? NULL : memory_resize(NULL, (board_count + 1) * sizeof *copy);
    if (copy) memcpy(copy, board, board_count * sizeof *copy);
    *units = board_count;
    return copy;
}

/* Another program copies something. */
static void copy_elsewhere(const uint16_t *units, size_t count) {
    memcpy(board, units, count * sizeof *units);
    board_count = count;
    is_ours = 0;
}

/* Says which expectation failed. */
static void expect(int is_right, const char *what) {
    if (is_right) return;
    printf("wrong: %s\n", what);
    ++failures;
}

/* 1 if the document's text is exactly this. */
static int has_text(const Editor *editor, const char *text, size_t length) {
    TextReader reader;
    size_t place;
    if (editor->document.length != length) return 0;
    reader_begin(&reader, &editor->document, 0);
    for (place = 0; place < length; ++place) if (text_byte(&reader, (uint32_t)place) != (uint8_t)text[place]) return 0;
    return 1;
}

/* 1 if the clipboard has exactly this text, given as Latin letters. */
static int board_has(const char *text, size_t length) {
    size_t place;
    if (board_count != length) return 0;
    for (place = 0; place < length; ++place) if (board[place] != (uint8_t)text[place]) return 0;
    return 1;
}

#define TEXT(editor, text) has_text(editor, text, sizeof text - 1)
#define BOARD(text) board_has(text, sizeof text - 1)
#define ELSEWHERE(units) copy_elsewhere(units, sizeof units / sizeof *units)

/* Pastes foreign letters of every kind into a new document, and copies them out again. */
static void check_letters(void) {
    static const uint16_t foreign[] = {'a', 0xE9, 13, 10, 'b', 10, 'c', 13, 'd', 0x201C, 'e', 0x201D, 0x2014, 0x2026, 0x200B, 9, 7, 0x0151, 0xD83D, 0xDE00, 0xD83D, 'z'};
    static const uint16_t simple[] = {'x', 'y'}, invisible[] = {0x200B, 0xFEFF}, own_breaks[] = {'p', 11, 'q', 12, 'r'};
    static const char result[] = "a\x82\r\nb\r\nc\r\nd\"e\"--...\t???z";
    const char *remark;
    Document document;
    Editor editor;
    uint32_t cursor = 0;
    int values[MOST_PROPERTIES], number;
    if (!document_new(&document, "")) { expect(0, "new document"); return; }
    editor_begin(&editor, &document);
    expect(!clipboard_can_paste(), "nothing to paste at first");
    ELSEWHERE(foreign);
    expect(clipboard_can_paste(), "foreign text can be pasted");
    expect(clipboard_paste(&editor, &cursor, 0, 0, &remark) == EDIT_DONE && remark, "foreign text with a remark");
    expect(TEXT(&editor, result), "foreign letters");
    expect(cursor == sizeof result - 1, "cursor behind the text");
    expect(edit_undo(&editor, &cursor) == EDIT_DONE && !editor.document.length, "one undo step");
    expect(edit_redo(&editor, &cursor) == EDIT_DONE && TEXT(&editor, result), "redo");
    /* Text put into bold letters is bold, and replaces the selection. */
    for (number = 0; number < MOST_PROPERTIES; ++number) values[number] = MIXED;
    values[BOLD] = 1;
    expect(edit_format_letters(&editor, cursor, 0, 2, values) == EDIT_DONE, "bold");
    ELSEWHERE(simple);
    expect(clipboard_paste(&editor, &cursor, 1, 2, &remark) == EDIT_DONE && !remark, "over a selection");
    {
        TextReader reader;
        reader_begin(&reader, &editor.document, 0);
        expect(letter_format_at(&reader, 0, NULL) == letter_format_at(&reader, 2, NULL) && letter_format_at(&reader, 2, NULL) != letter_format_at(&reader, 3, NULL), "looks of the neighbours");
        expect(text_byte(&reader, 1) == 'x' && text_byte(&reader, 2) == 'y' && text_byte(&reader, 3) == '\r', "text over a selection");
    }
    /* What is copied here goes out as text, but comes back whole. */
    expect(edit_copy(&editor, 0, 6) == EDIT_DONE && clipboard_give(&editor.document, 0, 6) && BOARD("axy\r\nb"), "copied text");
    cursor = editor.document.length;
    board[0] = '!';
    expect(clipboard_paste(&editor, &cursor, cursor, cursor, &remark) == EDIT_DONE && !remark, "own text");
    {
        TextReader reader;
        reader_begin(&reader, &editor.document, 0);
        expect(text_byte(&reader, cursor - 6) == 'a' && letter_format_at(&reader, cursor - 6, NULL) == letter_format_at(&reader, 0, NULL), "own text keeps its looks");
    }
    /* Hidden text goes out only when it is shown. */
    values[BOLD] = MIXED;
    values[HIDDEN] = 1;
    expect(edit_format_letters(&editor, 0, 1, 2, values) == EDIT_DONE, "hidden");
    view_settings.hidden_text = 0;
    expect(clipboard_give(&editor.document, 0, 5) && BOARD("ay\r\n"), "hidden text stays here");
    view_settings.hidden_text = 1;
    expect(clipboard_give(&editor.document, 0, 5) && BOARD("axy\r\n"), "shown hidden text goes along");
    /* Refusals change nothing. */
    {
        const uint32_t length = editor.document.length;
        ELSEWHERE(invisible);
        expect(clipboard_paste(&editor, &cursor, 0, 0, &remark) == EDIT_NOTHING && editor.document.length == length, "nothing but invisible letters");
        ELSEWHERE(simple);
        is_broken = 1;
        expect(clipboard_paste(&editor, &cursor, 0, 0, &remark) == EDIT_NOTHING && remark && editor.document.length == length, "a clipboard that fails");
        is_broken = 0;
    }
    cursor = 0;
    ELSEWHERE(own_breaks);
    expect(clipboard_paste(&editor, &cursor, 0, editor.document.length, &remark) == EDIT_DONE && TEXT(&editor, "p\x0Bq\r\nr"), "line and page breaks come in");
    expect(clipboard_give(&editor.document, 0, editor.document.length) && BOARD("p\r\nq\r\nr"), "line breaks go out");
    editor_free(&editor);
}

/* A long text keeps every letter on the way in and out. */
static void check_long(void) {
    enum { LENGTH = 300000 };
    static uint16_t units[LENGTH];
    const char *remark;
    Document document;
    Editor editor;
    uint32_t cursor = 0;
    size_t place;
    for (place = 0; place < LENGTH; ++place) units[place] = (uint16_t)(place % 60 == 58 ? 13 : place % 60 == 59 ? 10 : 'A' + place / 60 % 26);
    if (!document_new(&document, "LONG.TXT")) { expect(0, "new text"); return; }
    editor_begin(&editor, &document);
    copy_elsewhere(units, LENGTH);
    expect(clipboard_paste(&editor, &cursor, 0, 0, &remark) == EDIT_DONE && editor.document.length == LENGTH, "long text comes in");
    memset(board, 0, sizeof board);
    expect(clipboard_give(&editor.document, 0, LENGTH) && board_count == LENGTH && !memcmp(board, units, sizeof units), "long text goes out");
    editor_free(&editor);
}

/* Pastes into every place of a real file with footnotes; what is refused must change nothing, and undo brings all back. */
static void check_file(const char *path) {
    static const uint16_t foreign[] = {'o', 'n', 'e', 13, 10, 't', 'w', 'o'};
    const char *problem, *remark;
    Document document;
    Editor editor;
    uint32_t place, length;
    if (!document_open(&document, path, &problem)) { expect(0, problem); return; }
    editor_begin(&editor, &document);
    length = editor.document.length;
    ELSEWHERE(foreign);
    for (place = 0; place <= length; place += 37) {
        TextReader reader;
        uint32_t cursor = place;
        int result;
        reader_begin(&reader, &editor.document, place);
        if (text_byte(&reader, place) == LETTER_LF) continue; /* No place lies there. */
        result = clipboard_paste(&editor, &cursor, place, place, &remark);
        if (result != EDIT_DONE) { expect(editor.document.length == length, "a refusal changes nothing"); continue; }
        expect(editor.document.length == length + 8 && cursor == place + 8, "pasted into a file");
        expect(edit_undo(&editor, &cursor) == EDIT_DONE && editor.document.length == length, "undone in a file");
    }
    editor_free(&editor);
}

int main(int count, char **arguments) {
    if (count != 2 || !store_open(64) || !formats_open()) return 1;
    check_letters();
    check_long();
    check_file(arguments[1]);
    clipping_free();
    formats_close();
    store_close();
    expect(memory_in_use() == 0, "all memory given back");
    if (!failures) puts("same");
    return failures != 0;
}
