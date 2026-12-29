/* The window redraws only what it thinks has changed. This presses random keys on a made-up screen
 * and compares every result with a complete redraw, which a change of the screen's height causes. */
#include "../src/memory.h"
#include "../src/screen.h"
#include "../src/window.h"
#include "../src/preview.h"
#include "../src/file_box.h"
#include "../src/word_file.h"
#include "../src/text_file.h"

#include "../src/mouse.h"
#include "../src/utf8.h"
#include "../src/settings.h"
#include "../src/store.h"
#include "../src/codepage.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { HEIGHT = 25, WIDTH = 80, LAYOUT_KEY = 12 };
static long keys_wanted = 6000; /* A long document gets fewer, and no search for its words: that would take minutes. */
static int finds_words = 1;
static struct { uint32_t letter; Colors colors; } cells[HEIGHT + 1][WIDTH], remembered[HEIGHT + 1][WIDTH];
static int height = HEIGHT, step, keys_pressed, wrong, list_keys;
static int cursor_row, cursor_column, remembered_row, remembered_column;
static uint32_t last_key;
static uint32_t box_keys[8]; /* What is still to be typed in the Search or Replace box. */
static int box_key_count;
static int typed_ahead; /* How many keys still wait that were typed quickly after a letter. */
static const Document *checked_document;
static int wrong_text;
static int only_preview; /* 1 while the text preview is checked: the only key is Esc. */

/* Opens the simulated screen. */
int screen_open(void) { return 1; }
/* Leaves the simulated screen. */
void screen_close(void) {}
/* Keeps writes immediately visible to the checker. */
void screen_show(void) {}
/* Accept palette and mouse changes on the simulated screen. */
void screen_refresh_colors(void) {}
/* Reports the current simulated dimensions. */
void screen_size(int *rows, int *columns) { *rows = height; *columns = WIDTH; }
/* Records the cursor, including a hidden one. */
void screen_cursor(int row, int column) { cursor_row = row; cursor_column = column; }
/* Stores a Unicode letter and its colors in one cell. */
void screen_letter(int row, int column, uint32_t letter, Colors colors) {
    if (row < 0 || row >= height || column < 0 || column >= WIDTH) return;
    cells[row][column].letter = letter;
    cells[row][column].colors = colors;
}
/* Fills cells through the same clipping path. */
void screen_fill(int row, int column, int count, uint32_t letter, Colors colors) {
    while (count-- > 0) screen_letter(row, column++, letter, colors);
}
/* Stores a document's own letters. */
void screen_bytes(int row, int column, const uint8_t *bytes, unsigned count, int code_page, Colors colors) {
    for (; count; --count, ++bytes) screen_letter(row, column++, letter_from_byte(*bytes, code_page), colors);
}
/* Changes the colors of letters that are there. */
void screen_recolor(int row, int column, int count, Colors colors) {
    for (; count > 0; --count, ++column) if (row >= 0 && row < height && column >= 0 && column < WIDTH) cells[row][column].colors = colors;
}
/* Marks shaded letters in the part of the colors that nothing else uses. */
void screen_shade(int row, int column, int count, int percent) {
    for (; count > 0; --count, ++column)
        if (row >= 0 && row < height && column >= 0 && column < WIDTH)
            cells[row][column].colors = (Colors)((cells[row][column].colors & 0x0FFF) | (percent / 10 + 1) << 12);
}
/* Decodes interface text as UTF-8 before storing cells. */
void screen_write(int row, int column, const char *text, size_t length, Colors colors) {
    size_t place, size;
    for (place = 0; place < length; place += size) screen_letter(row, column++, letter_at(text, length, place, &size), colors);
}

/* Mix clipboard keys into ordinary edits, especially after extending a selection. */
static uint32_t random_key(void) {
    static const uint32_t others[] = {KEY_UP, KEY_DOWN, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_HOME, KEY_END, KEY_PAGE_UP,
                                      KEY_PAGE_DOWN, KEY_CONTROL_HOME, KEY_CONTROL_END, KEY_CONTROL_LEFT, KEY_CONTROL_RIGHT,
                                      KEY_SHIFT + KEY_CONTROL_LEFT, KEY_SHIFT + KEY_CONTROL_RIGHT, KEY_SHIFT + KEY_UP, KEY_SHIFT + KEY_DOWN,
                                      KEY_SHIFT + KEY_LEFT, KEY_SHIFT + KEY_RIGHT, KEY_SHIFT + KEY_HOME,
                                      KEY_SHIFT + KEY_END, KEY_SHIFT + KEY_PAGE_UP, KEY_SHIFT + KEY_PAGE_DOWN,
                                      KEY_SHIFT + KEY_CONTROL_HOME, KEY_SHIFT + KEY_CONTROL_END, KEY_F2, KEY_F4, 6, KEY_F3, KEY_CONTROL_BACKSPACE,
                                      2, 21, 13, 9, 25, 26, 26, 24, 3, 22};
    const int choice = rand() % 100;
    if (last_key >= KEY_SHIFT + KEY_UP && last_key <= KEY_SHIFT + KEY_CONTROL_RIGHT && choice < 35) {
        static const uint32_t after_selection[] = {24, 3, 22, 8, KEY_DELETE, 13, 9, 'a'};
        return after_selection[(size_t)rand() % (sizeof after_selection / sizeof *after_selection)];
    }
    if (rand() % 150 == 0) return LAYOUT_KEY;
    if (rand() % 1000 == 0) return 1; /* Select All rarely, so most edits keep a substantial document. */
    if (choice < 45) return (uint32_t)('a' + rand() % 26);
    if (choice < 58) return ' ';
    if (choice < 68) return 8;
    if (choice < 78) return KEY_DELETE;
    return others[(size_t)rand() % (sizeof others / sizeof *others)];
}

/* Compares the screen, but not the bottom line, which shows messages only once. */
static void compare_screens(void) {
    if (memcmp(cells, remembered, sizeof cells[0] * (HEIGHT - 3)) == 0 &&
        cursor_row == remembered_row && cursor_column == remembered_column) return;
    if (!wrong++) {
        int row, column;
        printf("wrong after key %d (%lx); cursor %d,%d, should be %d,%d\n", keys_pressed, (unsigned long)last_key,
               remembered_row, remembered_column, cursor_row, cursor_column);
        for (row = 0; row < HEIGHT; ++row) for (column = 0; column < WIDTH; ++column)
            if (memcmp(&cells[row][column], &remembered[row][column], sizeof cells[0][0]) != 0) {
                printf("row %d column %d: %lx %x, should be %lx %x\n", row, column, (unsigned long)remembered[row][column].letter,
                       remembered[row][column].colors, (unsigned long)cells[row][column].letter, cells[row][column].colors);
                break;
            }
    }
}

/* Fold ASCII case so that capitals formatting does not change the comparison. */
static uint32_t folded(uint32_t letter) {
    return letter >= 'A' && letter <= 'Z' ? letter + ('a' - 'A') : letter;
}

/* Treat ordinary letters as words, ignoring punctuation and controls, and digits: footnotes show those. */
static int word_letter(uint32_t letter) {
    return (letter >= 'a' && letter <= 'z') || (letter >= 'A' && letter <= 'Z') ||
           (letter >= 0xC0 && letter < 0x2190);
}

/* Match screen letters against stored text, skipping hidden and control letters. */
static int find_word(TextReader *reader, const uint32_t *word, int length, uint32_t *place, uint32_t limit) {
    uint32_t candidate;
    for (candidate = *place; candidate < limit; ++candidate) {
        uint32_t scan = candidate;
        int matched = 0;
        const int first = text_byte(reader, candidate); /* Most places are out at once, without asking for their format. */
        if (first < 32 || folded(letter_from_byte((uint8_t)first, checked_document->code_page)) != folded(word[0])) continue;
        while (scan < limit && matched < length) {
            size_t size;
            const uint8_t *bytes;
            unsigned format = letter_format_at(reader, scan, NULL);
            int byte = text_byte(reader, scan++);
            bytes = format_bytes(LETTER_FORMATS, format, &size);
            if (byte < 32) continue;
            if (folded(letter_from_byte((uint8_t)byte, checked_document->code_page)) != folded(word[matched])) {
                if (letter_look(bytes, size) & LOOK_HIDDEN) continue;
                break;
            }
            ++matched;
        }
        if (matched == length) { *place = scan; return 1; }
    }
    return 0;
}

/* Find each row's words in reading order, without predicting any line breaks or indents.
   The first word is looked for from `*place` on, and that is set behind it; later rows may skip 4096 bytes of hidden text.
   Line-drawing rows are rulers or break markers and have no prose to check. Returns 1 if all words are found, 0 if one
   isn't, and -1 if that is the first one. */
static int find_rows(uint32_t *start, uint32_t *missing, int *missing_length, int *missing_row) {
    TextReader reader;
    uint32_t place = *start;
    int row, have_previous = 0;
    reader_begin(&reader, checked_document, 0);
    for (row = 3; row < HEIGHT - 3; ++row) {
        int column, first = 1, last = WIDTH - 1, ruler = 0;
        uint32_t limit = checked_document->length;
        for (column = first; column < last; ++column)
            if (cells[row][column].letter >= 0x2500 && cells[row][column].letter <= 0x259f) ruler = 1;
        if (ruler) continue;
        while (first < last && cells[row][first].letter == ' ') ++first;
        while (last > first && cells[row][last - 1].letter == ' ') --last;
        if (have_previous && limit - place > 4096) limit = place + 4096;
        for (column = first; column < last;) {
            uint32_t word[WIDTH];
            int length = 0;
            while (column < last && !word_letter(cells[row][column].letter)) ++column;
            while (column < last && word_letter(cells[row][column].letter)) word[length++] = cells[row][column++].letter;
            if (!length) continue;
            if (!find_word(&reader, word, length, &place, limit)) {
                memcpy(missing, word, (size_t)length * sizeof *word);
                *missing_length = length;
                *missing_row = row;
                return have_previous ? 0 : -1;
            }
            if (!have_previous) *start = place;
            have_previous = 1;
        }
    }
    return 1;
}

/* Looks for the visible text in the document. A common first word may stand in several places, so all are tried. */
static void check_text_rows(void) {
    uint32_t place = 0, word[WIDTH], other[WIDTH];
    int length = 0, row = 0, number, other_length, other_row;
    int found = find_rows(&place, word, &length, &row);
    while (!found) found = find_rows(&place, other, &other_length, &other_row);
    if (found > 0 || wrong_text++) return;
    printf("document text differs after key %d, row %d: ", keys_pressed, row);
    for (number = 0; number < length; ++number) printf(word[number] < 127 ? "%c" : "<%x>", (int)word[number]);
    puts("");
}

/* 1 in Layout view, by the status line. Its columns stand side by side, so the text can't be looked for row by row. */
static int shows_layout(void) {
    int column;
    for (column = 0; column < 44; ++column) if (cells[HEIGHT - 2][column].letter == 'L' && cells[HEIGHT - 2][column + 1].letter == 'a') return 1;
    return 0;
}

/* Lets the program count pages for a while; before the screens are compared, until it is done. */
int screen_key_waiting(void) { return typed_ahead || (step == 0 && rand() % 8 == 0); }

/* The mouse needs nothing here, and a held button repeats at once. */
void screen_use_mouse(int wanted) { (void)wanted; }
/* A longer wait is the pause before the pages are counted, which must go on here, or the count would never be checked. */
int screen_key_within(int ticks) { return ticks <= 1 || screen_key_waiting(); }

/* Something random that a mouse does to the text, ruler, scroll bars or the ribbon's buttons, but not what opens a box. */
static uint32_t random_mouse(void) {
    static int is_down;
    const int choice = rand() % 10;
    memset(&mouse, 0, sizeof mouse);
    mouse.button = 1;
    mouse.row = 3 + rand() % (HEIGHT - 5);
    mouse.column = rand() % 4 ? rand() % WIDTH : WIDTH - 1;
    if (choice < 2) mouse.kind = rand() % 2 ? MOUSE_WHEEL_UP : MOUSE_WHEEL_DOWN;
    else if (is_down) {
        mouse.kind = choice < 6 ? MOUSE_MOVE : MOUSE_RELEASE;
        if (mouse.kind == MOUSE_RELEASE) is_down = 0;
    } else {
        mouse.kind = MOUSE_PRESS;
        is_down = 1;
        mouse.shift = choice == 9;
        mouse.double_click = choice == 8 && mouse.row > 3;
        if (choice == 7) { mouse.row = 1; mouse.column = WIDTH - 28 + rand() % 28; }
    }
    return KEY_MOUSE;
}

/* Gets ready what to type in the box for finding or replacing, the last key first. */
static void plan_box(int replaces) {
    static const char letters[] = "etaons";
    box_key_count = 0;
    box_keys[box_key_count++] = 27; 
    if (!replaces) box_key_count = 0;
    box_keys[box_key_count++] = !replaces ? 13 : rand() % 8 ? KEY_ALT + 'r' : KEY_ALT + 'a';
    if (replaces) { box_keys[box_key_count++] = (uint32_t)('a' + rand() % 26); box_keys[box_key_count++] = 9; }
    box_keys[box_key_count++] = (uint32_t)letters[rand() % 6];
    box_keys[box_key_count++] = (uint32_t)letters[rand() % 6];
}

/* A random key, then two changes of height, over and over. */
uint32_t screen_key(void) {
    if (only_preview) return 27;
    if (keys_pressed > keys_wanted) return 'd'; /* Don't save. */
    if (step == 2) { compare_screens(); if (finds_words && !shows_layout()) check_text_rows(); }
    if (step == 0 || step == 2) {
        if (keys_pressed == keys_wanted) return keys_pressed++, 17; /* Ctrl+Q */
        ++keys_pressed;
        step = 3;
        last_key = rand() % 4 ? random_key() : random_mouse();
        if (((last_key >= 'a' && last_key <= 'z') || last_key == ' ') && rand() % 2) typed_ahead = 1 + rand() % 14;
        if (last_key == 6 || last_key == KEY_CONTROL_BACKSPACE) plan_box(last_key != 6);
        if (last_key == KEY_F2 || last_key == KEY_F4) list_keys = 1 + rand() % 4;
        return last_key;
    }
    if (typed_ahead) { /* Mostly letters: only those can wait to be drawn. */
        static const uint32_t others[] = {8, 8, 13, KEY_DELETE, KEY_LEFT, KEY_DOWN, 26, 9};
        --typed_ahead;
        if (rand() % 12 == 0) return others[(size_t)rand() % (sizeof others / sizeof *others)];
        return rand() % 5 ? (uint32_t)('a' + rand() % 26) : ' ';
    }
    if (box_key_count) return box_keys[--box_key_count];
    if (list_keys) return --list_keys ? KEY_DOWN : rand() % 4 ? 13 : 27; /* In the list that this key dropped. */
    if (step == 3) {
        memcpy(remembered, cells, sizeof cells);
        remembered_row = cursor_row;
        remembered_column = cursor_column;
        /* Clear every cell so the reference redraw cannot inherit copied rows. */
        memset(cells, 0, sizeof cells);
        height = HEIGHT + 1;
        step = 1;
    } else {
        height = HEIGHT;
        step = 2;
    }
    return KEY_RESIZED;
}

/* No file is chosen here: random keys must never write one. */
int file_box(const Backdrop *backdrop, int kind, char path[PATH_ROOM], int *is_text) {
    (void)backdrop; (void)kind; (void)path; (void)is_text;
    return 0;
}

/* Opens storage and a sample, then checks random edits and redraws. */
/* 1 if a row of the screen has all these words, in this order. */
static int has_words(const char *const *words) {
    int row;
    for (row = 0; row < height; ++row) {
        char text[WIDTH + 1];
        const char *place = text;
        int column, number;
        for (column = 0; column < WIDTH; ++column) text[column] = (char)(cells[row][column].letter < 127 ? cells[row][column].letter : '?');
        text[WIDTH] = 0;
        for (number = 0; words[number] && (place = strstr(place, words[number])) != NULL; ++number) place += strlen(words[number]);
        if (!words[number]) return 1;
    }
    return 0;
}

/* Shows the newsletter's columns in the text preview: each must have its own words. Returns 1 if they are wrong. */
static int check_text_preview(Editor *editor) {
    static const char *const words[] = {"Members gathered", "spools to the next", "which finger", NULL};
    static Window window;
    Preview preview;
    int is_wrong;
    memset(&preview, 0, sizeof preview);
    window.editor = editor;
    strcpy(window.path, "NEWSLET.DOC");
    preview.window = &window;
    preview.pages = print_begin(&editor->document);
    if (!preview.pages) return 1;
    print_largest_paper(preview.pages, &preview.widest, &preview.highest);
    only_preview = 1;
    preview_count(&preview, 0, 0);
    text_preview(&preview, NULL);
    only_preview = 0;
    is_wrong = !has_words(words);
    print_end(preview.pages);
    memory_free(preview.tops);
    return is_wrong;
}

int main(int argument_count, char **arguments) {
    Document document;
    Editor editor;
    const char *problem;
    if (argument_count < 2 || !store_open(8) || !formats_open()) return 1;
    if (!document_open(&document, arguments[1], &problem)) {
        puts(problem);
        formats_close();
        store_close();
        return 1;
    }
    if (argument_count > 3) { keys_wanted = atol(arguments[3]); finds_words = 0; }
    srand(argument_count > 2 ? (unsigned)atoi(arguments[2]) : 7);
    document.cannot_save = NULL; /* Else a box about it would be the first thing on the screen. */
    editor_begin(&editor, &document);
    checked_document = &editor.document;
    if (argument_count > 2 && !strcmp(arguments[2], "preview")) {
        wrong = check_text_preview(&editor);
        keys_wanted = 0;
    } else window_run(&editor, arguments[1], NULL);
    editor_free(&editor);
    clipping_free();
    settings_end(); /* It keeps the message that Layout view couldn't be remembered. */
    formats_close();
    store_close();
    printf("%s: %ld keys, %d screens wrong, %d text checks wrong\n", arguments[1], keys_wanted, wrong, wrong_text);
    return wrong || wrong_text || memory_in_use();
}

/* Moves simulated cells exactly as the DOS screen moves retained rows. */
int screen_move_rows(int top, int left, int count, int width, int distance) {
    int row = distance > 0 ? count - 1 : 0;
    int end = distance > 0 ? distance - 1 : count + distance;
    int step = distance > 0 ? -1 : 1;
    for (; row != end; row += step)
        memmove(&cells[top + row][left], &cells[top + row - distance][left], (size_t)width * sizeof cells[0][0]);
    return 1;
}

/* Moves the rest of the cursor's line and puts a letter there, as the DOS screen does. */
int screen_insert(int behind, uint32_t letter) {
    int column;
    if (cursor_row < 0 || cursor_column + 1 >= behind) return 0;
    for (column = behind - 1; column > cursor_column; --column) cells[cursor_row][column] = cells[cursor_row][column - 1];
    cells[cursor_row][cursor_column].letter = letter;
    ++cursor_column;
    return 1;
}

/* Some drawings seem to take long. */
int screen_is_slow(void) { return 0; }
unsigned screen_ticks(void) {
    static unsigned ticks;
    return ticks += (unsigned)rand() % 3;
}
