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
#include "../src/insert.h"
#include "../src/layout_view.h"
#include "../src/word_count.h"
#include "../src/spelling_command.h"
#include "../src/printer.h"
#include "../src/port.h"
#include "../src/queue.h"
#include "../src/edit_parts.h"
#include "../src/properties.h"
#include "../src/styles.h"
#include "../src/view_settings.h"
#include <assert.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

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
static int hidden_script, hidden_script_step, hidden_script_column; /* Deterministic visible movement and deletion. */
static int only_preview; /* 1 while the text preview is checked: the only key is Esc. */
static const uint32_t *go_keys; /* A deterministic dialog script, or NULL for random editing. */
static size_t go_key_count, go_key_next; /* Bounds of the current script. */
static int cancel_count; /* Let Esc arrive during pagination rather than before OK. */
static size_t spelling_step; /* The next thing the mouse does in the Spelling box. */
static int spelling_script; /* Checks Spelling screens while ordinary window keys drive the command. */
static int shortcut_script; /* Verify each shortcut actually opens the Go To box. */

/* Shared with the scripted shortcut checks below. */
static int has_words(const char *const *words);
static int word_count_test, count_key, cancelled_count; /* Deterministic menu and dialog checks. */
static const char *const *count_expected; /* Five document rows, five selection rows, then both note counts. */
static int count_selected; /* Whether the test extended a selection before opening Utilities. */
static uint32_t count_from, count_to; /* Bounds selected with ordinary movement keys. */
static int count_move; /* Which movement key is next. */
static int count_close_mode, count_mouse_down; /* Alternate OK shortcuts, Enter, Esc, and a mouse click. */
static uint32_t word_count_key(void); /* Defined beside the screen assertions below. */
static int word_count_waiting(void); /* Only a requested cancellation is queued during long work. */

/* A made-up printer at LPT1, and the same at COM1. It keeps what it gets, and has its troubles when a check wants them. */
static uint8_t *printed;
static size_t printed_count, printed_room, trouble_at; /* Before this byte it runs out of paper, */
static int trouble_polls, start_trouble;               /* for so many looks at it; and for so many it is off at first. */
static int refuses_some;                               /* Some bytes only go through when they are sent again. */
static unsigned sends;
static int is_other_program, begun, ended, is_held; /* COM1 belongs to a mouse; how often a port was prepared and left; it sent XOFF. */
static SerialSettings serial_seen;
int port_exists(int port) { return port == 0 || port == FIRST_SERIAL; }
int port_begin(int port, const SerialSettings *settings, int may_take) {
    assert(port_exists(port) && begun == ended);
    if (port && is_other_program && !may_take) return PORT_IN_USE;
    serial_seen = *settings;
    ++begun;
    return PORT_READY;
}
void port_end(int port) { assert(port_exists(port)); ++ended; assert(begun == ended); }
void port_forget_wait(int port) { assert(port == FIRST_SERIAL); is_held = 0; }
int port_state(int port) {
    assert(port_exists(port) && begun == ended + 1);
    if (is_held) return PORT_HELD;
    if (start_trouble) { --start_trouble; return PORT_OFF_LINE; }
    if (printed_count == trouble_at && trouble_polls) { --trouble_polls; return PORT_NO_PAPER; }
    return PORT_READY;
}
int port_send(int port, int byte) {
    assert(port_exists(port) && begun == ended + 1);
    if (refuses_some && ++sends % 97 == 0) return 0;
    if (printed_count == printed_room) { printed_room = printed_room * 2 + 4096; printed = realloc(printed, printed_room); assert(printed); }
    printed[printed_count++] = (uint8_t)byte;
    return 1;
}

/* Made-up printers of Linux or Windows, so that no check can reach a real one. Most checks have none. Odd takes only its own bytes, Lost refuses. */
static const char *const queue_names[] = {"Usual", "Odd", "Lost"};
static int queues_there, queue_jobs, queue_pdf; /* How many there are; how many jobs came; whether the last one was drawn pages. */
static unsigned queue_first, queue_last, queue_copies;
int queues_find(void) { return queues_there; }
const char *queue_name(int number) { assert(number >= 0 && number < queues_there); return queue_names[number]; }
void queues_free(void) {}
const char *queue_wants_bytes(const char *name) { return strcmp(name, "Odd") ? NULL : "It takes only its own codes."; }
int queue_file_begin(char *path, size_t room) { /* check.py names the folder; several checks run at once. */
    return snprintf(path, room, "%s/queue%ld.prn", getenv("TEMP"), (long)getpid()) < (int)room;
}
void queue_file_end(const char *path) { remove(path); }
const char *queue_send_bytes(const char *name, const char *path, unsigned copies) {
    FILE *const file = fopen(path, "rb");
    int byte;
    assert(file && queues_there);
    printed_count = 0;
    while ((byte = getc(file)) != EOF) {
        if (printed_count == printed_room) { printed_room = printed_room * 2 + 4096; printed = realloc(printed, printed_room); assert(printed); }
        printed[printed_count++] = (uint8_t)byte;
    }
    fclose(file);
    ++queue_jobs;
    queue_pdf = 0;
    queue_copies = copies;
    return strcmp(name, "Lost") ? NULL : "It is lost.";
}
/* Keeps what was wanted of the drawn pages. */
static const char *take_pages(const QueueWishes *wishes) {
    assert(queues_there);
    ++queue_jobs;
    queue_pdf = 1;
    queue_first = wishes->first;
    queue_last = wishes->last;
    queue_copies = wishes->copies;
    return NULL;
}
#ifdef _WIN32
const char *queue_draw(PrintPages *pages, const char *name, const QueueWishes *wishes, int *was_stopped) {
    (void)pages; (void)name;
    *was_stopped = 0;
    return take_pages(wishes);
}
#else
const char *queue_send_pdf(const char *name, const char *path, const QueueWishes *wishes) {
    char start[5] = "";
    FILE *const file = fopen(path, "rb");
    (void)name;
    assert(file && fread(start, 1, 4, file) == 4 && !strcmp(start, "%PDF"));
    fclose(file);
    return take_pages(wishes);
}
#endif

/* The other programs of a made-up Windows never copy anything. */
uint16_t *screen_clipboard_room(size_t units) { (void)units; return NULL; }
int screen_clipboard_give(int is_filled) { (void)is_filled; return 1; }
int screen_clipboard_is_ours(void) { return 1; }
int screen_clipboard_has_text(void) { return 0; }
uint16_t *screen_clipboard_take(size_t *units) { *units = 0; return NULL; }

/* It can't show dots either, so Print Preview shows its pages as text here. */
int screen_picture_size(int *width, int *height, const char **reason) { *width = *height = 0; *reason = "this is a check"; return 0; }
int screen_picture_show(const uint8_t *dots, int width, int height, const uint32_t *colors, int count) {
    (void)dots; (void)width; (void)height; (void)colors; (void)count;
    return 0;
}
void screen_picture_hide(void) {}
int screen_picture_dpi(void) { return 150; }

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
int screen_key_waiting(void) {
    if (hidden_script == 3 && !hidden_script_step) return 1;
    if (go_keys) return cancel_count && go_key_next < go_key_count && go_keys[go_key_next] == 27 && printed_count >= trouble_at; /* Not before the printer stops. */
    if (word_count_test) return count_key < 2 || count_key >= 3 || word_count_waiting();
    return typed_ahead || (step == 0 && rand() % 8 == 0);
}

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

/* Verify raw stored text and the visible cursor before delivering the next scripted key. */
static uint32_t hidden_script_key(void) {
    if (hidden_script == 3) {
        static const uint32_t cancel_keys[] = {27,17,'d'};
        if (hidden_script_step == 1) assert(view_settings.hidden_text && checked_document->length == HIDDEN_PROGRESS_STEP * 3ul);
        assert(hidden_script_step < 3);
        return cancel_keys[hidden_script_step++];
    }
    if (hidden_script == 2) {
        static const uint32_t empty_keys[] = {KEY_CONTROL_HOME, KEY_RIGHT, KEY_LEFT, KEY_HOME, KEY_END, KEY_UP,
            KEY_DOWN, KEY_PAGE_UP, KEY_PAGE_DOWN, KEY_CONTROL_LEFT, KEY_CONTROL_RIGHT, KEY_DELETE, 8, 17, 'd'};
        if (!hidden_script_step) hidden_script_column = cursor_column;
        if (hidden_script_step < 14) {
            assert(checked_document->length == 8);
            assert(cursor_column == hidden_script_column);
        }
        assert(hidden_script_step < (int)(sizeof empty_keys / sizeof *empty_keys));
        return empty_keys[hidden_script_step++];
    }
    static const uint32_t keys[] = {KEY_RIGHT, KEY_LEFT, KEY_RIGHT, 8, 26, KEY_HOME,
        KEY_DELETE, 26, KEY_RIGHT, KEY_DELETE, 26, KEY_SHIFT+KEY_CONTROL_HOME, KEY_DELETE, 26, KEY_CONTROL_RIGHT, KEY_CONTROL_LEFT, KEY_ALT+'v', 'e', 'h', 13, KEY_ALT+'v', 'e', 'h', 13, 17, 'd'};
    static const int columns[] = {0,1,0,1,0,1,0,0,0,1,1,1,0,0,0};
    static const char *const text[] = {"asecretb","asecretb","asecretb","asecretb","secretb","asecretb",
        "asecretb","secretb","asecretb","asecretb","asecret","asecretb","asecretb","b","asecretb"};
    TextReader reader;
    uint32_t place;
    if (!hidden_script_step) hidden_script_column = cursor_column;
    if (hidden_script_step < 15) {
        if (cursor_column != hidden_script_column + columns[hidden_script_step])
            fprintf(stderr,"hidden script step %d: column %d, expected %d\n",hidden_script_step,cursor_column,hidden_script_column+columns[hidden_script_step]);
        assert(cursor_column == hidden_script_column + columns[hidden_script_step]);
        assert(checked_document->length == strlen(text[hidden_script_step]));
        reader_begin(&reader, checked_document, 0);
        for (place = 0; place < checked_document->length; ++place)
            assert(text_byte(&reader, place) == text[hidden_script_step][place]);
    }
    if (hidden_script_step == 15) assert(cursor_column == hidden_script_column + 2);
    if (hidden_script_step == 16) assert(cursor_column == hidden_script_column);
    if (hidden_script_step == 20 || hidden_script_step == 24) {
        assert(view_settings.hidden_text == (hidden_script_step == 20));
        assert(checked_document->length == 8 && cursor_column == hidden_script_column);
    }
    assert(hidden_script_step < (int)(sizeof keys / sizeof *keys));
    return keys[hidden_script_step++];
}

/* A random key, then two changes of height, over and over. */
/* The mouse in the Spelling box: click behind the first letter of the field, two presses on the list's lower arrow, the
   wheel, and a double click on the last row in sight. The field is found by its label. */
static uint32_t spelling_mouse(void) {
    static const struct { int row, column, kind, twice; } steps[] = {
        {0, 1, MOUSE_PRESS, 0}, {0, 1, MOUSE_RELEASE, 0}, {5, 47, MOUSE_PRESS, 0}, {5, 47, MOUSE_RELEASE, 0},
        {3, 2, MOUSE_WHEEL_UP, 0}, {3, 2, MOUSE_WHEEL_DOWN, 0}, {3, 2, MOUSE_WHEEL_DOWN, 0}, {5, 2, MOUSE_PRESS, 1}
    };
    int row = 0, column = 0, found = 0;
    for (row = 0; row < height && !found; ++row)
        for (column = 0; column + 9 < WIDTH && !found; ++column) {
            int letter = 0;
            while (letter < 9 && cells[row][column + letter].letter == (uint8_t)"Change to"[letter]) ++letter;
            found = letter == 9;
        }
    assert(found && spelling_step < sizeof steps / sizeof *steps);
    row -= 1; column += 16; /* Both loops have gone one too far; the field is 17 columns behind its label. */
    memset(&mouse, 0, sizeof mouse);
    mouse.row = row + steps[spelling_step].row;
    mouse.column = column + steps[spelling_step].column;
    mouse.kind = steps[spelling_step].kind;
    mouse.button = mouse.kind == MOUSE_WHEEL_UP || mouse.kind == MOUSE_WHEEL_DOWN ? 0 : 1;
    mouse.double_click = steps[spelling_step++].twice;
    return KEY_MOUSE;
}

uint32_t screen_key(void) {
    if (go_keys) {
        if (spelling_script == 1 && (go_key_next == 1 || go_key_next == 6 || go_key_next == 7)) {
            static const char *const title[] = {"Spelling", NULL};
            static const char *const words[][3] = {{"Not in the list:", "teh", NULL}, {"Not in the list:", "qzxv", NULL},
                                                  {"Not in the list:", "blarg", NULL}};
            assert(has_words(title));
            assert(has_words(words[go_key_next == 1 ? 0 : go_key_next == 6 ? 1 : 2]));
        }
        if (spelling_script == 2 && go_key_next == 2) {
            static const char *const reason[] = {"words/american.lex is missing", NULL};
            assert(has_words(reason));
        }
        if (spelling_script == 2 && go_key_next == 4) {
            static const char *const missing[] = {"word list", NULL};
            assert(has_words(missing));
        }
        if (shortcut_script && (go_key_next == 1 || go_key_next == 3 || go_key_next == 6)) {
            static const char *const title[] = {"Go To", NULL};
            if (!has_words(title)) ++wrong;
        }
        if (spelling_script == 3 && go_key_next < go_key_count && go_keys[go_key_next] == KEY_MOUSE) { ++go_key_next; return spelling_mouse(); }
        if (go_key_next < go_key_count) return go_keys[go_key_next++];
        if (++wrong > 500) { /* Esc doesn't lead out of it. */
            int row, column;
            puts("The keys of a script ended too early, on this screen:");
            for (row = 0; row < height; ++row) {
                for (column = 0; column < WIDTH; ++column) putchar(cells[row][column].letter < 127 ? (int)cells[row][column].letter : '#');
                putchar('\n');
            }
            exit(1);
        }
        return 27;
    }
    if (word_count_test) return word_count_key();
    if (hidden_script) return hidden_script_key();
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

/* Compares a right-aligned numeric cell exactly, so a small number cannot match part of a larger one. */
static void count_cell(int row, int first, int end, const char *expected) {
    char text[30];
    int used = 0;
    while (first < end && cells[row][first].letter == ' ') ++first;
    while (first < end) text[used++] = (char)cells[row][first++].letter;
    text[used] = 0;
    if (strcmp(text, expected)) { fprintf(stderr, "count row %d: '%s', expected '%s'\n", row, text, expected); abort(); }
}

/* Offers Esc only after the desired progress panel is visible. */
static int word_count_waiting(void) {
    const char *words[] = {cancel_count == 1 ? "Counting the words:" : "Counting the pages:", NULL};
    return cancel_count && !cancelled_count && has_words(words);
}

/* Drives the real Utilities menu, selection keys, and the modal box; verifies its values before closing it. */
static uint32_t word_count_key(void) {
    if (word_count_waiting()) { cancelled_count = 1; return 27; }
    if (count_selected && count_move < (int)count_to) {
        uint32_t key = count_move < (int)count_from ? KEY_RIGHT : KEY_SHIFT + KEY_RIGHT;
        ++count_move;
        return key;
    }
    if (count_key == 0) { ++count_key; return KEY_ALT + 'u'; }
    if (count_key == 1) { ++count_key; return 'w'; }
    if (count_key == 2) {
        const char *words[] = {"Letters without spaces", NULL};
        int row;
        assert(has_words(words) == (cancel_count != 1));
        if (cancel_count != 1) {
            for (row = 0; row < 5; ++row) {
                if (!row && cancel_count == 2) {
                    const char *least[] = {"Pages", "at least ", NULL};
                    assert(has_words(least));
                } else count_cell(8 + row, 52, 73, count_expected[row]);
                if (count_selected) count_cell(8 + row, 36, 49, row ? count_expected[5 + row] : "");
            }
            count_cell(14, 52, 73, count_expected[10]);
            if (count_selected) count_cell(14, 36, 49, count_expected[11]);
        }
    }
    if (count_key == 4 && count_close_mode == 3) {
        memset(&mouse, 0, sizeof mouse);
        mouse.row = 16;
        mouse.column = 66;
        mouse.button = 1;
        mouse.kind = count_mouse_down ? MOUSE_RELEASE : MOUSE_PRESS;
        count_mouse_down = !count_mouse_down;
        if (!count_mouse_down) ++count_key;
        return KEY_MOUSE;
    }
    ++count_key;
    if (cancel_count == 1) return count_key == 3 ? 17 : 'd';
    if (count_key == 3) return 9;
    if (count_key == 4) return KEY_SHIFT + 9;
    if (count_key == 5) return count_close_mode == 1 ? 13 : count_close_mode == 2 ? 27 : KEY_ALT + 'o';
    return count_key == 6 ? 17 : 'd';
}

/* Adds raw fixture bytes through the same disk-backed pieces as a loaded document. */
static void count_fixture(Document *document, const char *bytes, size_t length) {
    Piece piece;
    assert(make_piece(&piece, bytes, length, 0, 0));
    assert(pieces_replace(document, document->length, document->length, &piece, 1));
    document->main_end = document->length;
}

/* Runs one fixture through the real window, including progress cancellation and the menu's marked letter. */
static void count_window(Editor *editor, const char *const *expected, uint32_t from, uint32_t to, int cancel) {
    word_count_test = 1;
    count_key = count_move = cancelled_count = count_mouse_down = 0;
    count_expected = expected;
    count_selected = from < to;
    count_from = from;
    count_to = to;
    cancel_count = cancel;
    window_run(editor, "", NULL);
    assert(count_key >= (cancel == 1 ? 3 : 6));
    if (cancel) assert(cancelled_count);
    word_count_test = 0;
}

/* Covers whitespace, boundaries, formatting, notes, code pages, long streaming input, and both kinds of Esc. */
static void check_word_count(void) {
    static const char *const empty[] = {"1", "0", "0", "0", "0", "", "0", "0", "0", "0", "0", "0"};
    static const char *const spaces[] = {"1", "0", "0", "4", "0", "", "0", "0", "0", "0", "0", "0"};
    static const char *const syntax[] = {"1", "5", "28", "34", "2", "", "0", "0", "0", "0", "0", "0"};
    static const char *const controls[] = {"2", "9", "17", "19", "2", "", "0", "0", "0", "0", "0", "0"};
    static const char *const selected[] = {"1", "2", "12", "13", "1", "", "1", "3", "3", "1", "0", "0"};
    static const char *const hidden[] = {"1", "2", "14", "15", "1", "", "0", "0", "0", "0", "0", "0"};
    static const char *const notes[] = {"1", "1", "4", "4", "1", "", "0", "0", "0", "0", "4", "1"};
    static const char *const large[] = {"", "81,920", "327,680", "409,600", "1", "", "0", "0", "0", "0", "0", "0"};
    static const char *const million[] = {"", "81,920", "327,680", "1,234,567", "1", "", "0", "0", "0", "0", "0", "0"};
    const char *texts[] = {"", "   \t\r\n\r\n", "don't well-known - !!! 123\r\n\r\ncaf\x82 \x82 \xC4\r\n",
                          "ab\x1f" "cd\xff" "ef\tgh\vij\x0e" "kl\fmn\x01\x02\x03", "alphabet soup", "alphaSECRETbeta gamma",
                          "body\x05\r\n\x05" "foot words\r\n\x04" "note text\r\n"};
    const char *const *expected[] = {empty, spaces, syntax, controls, selected, hidden, notes};
    unsigned fixture;
    for (fixture = 0; fixture < sizeof texts / sizeof *texts; ++fixture) {
        Document document;
        Editor editor;
        assert(document_begin(&document));
        if (*texts[fixture]) count_fixture(&document, texts[fixture], strlen(texts[fixture]));
        if (fixture == 6) document.main_end = 7;
        editor_begin(&editor, &document);
        if (fixture == 5) {
            int values[LETTER_PROPERTIES], property;
            for (property = 0; property < LETTER_PROPERTIES; ++property) values[property] = MIXED;
            values[HIDDEN] = 1;
            assert(edit_format_letters(&editor, 0, 5, 11, values) == EDIT_DONE);
            values[HIDDEN] = MIXED;
            values[BOLD] = 1;
            assert(edit_format_letters(&editor, 0, 11, 15, values) == EDIT_DONE);
        }
        count_close_mode = fixture % 4;
        count_window(&editor, expected[fixture], fixture == 4 ? 2 : fixture == 6 ? 8 : 0,
                     fixture == 4 ? 5 : fixture == 6 ? 12 : 0, 0);
        editor_free(&editor);
    }
    {
        const char *problem = NULL;
        Document document;
        Editor editor;
        Style style;
        StyleSheet *sheet = style_sheet_empty(&problem), *changed;
        Piece mark;
        uint8_t bytes[255], paragraph_style = 61 * 2 + 1;
        int values[LETTER_PROPERTIES], property;
        size_t length;
        assert(sheet && style_plain(61, &style));
        for (property = 0; property < LETTER_PROPERTIES; ++property) values[property] = MIXED;
        values[HIDDEN] = 1;
        length = properties_change(bytes, 0, values, 1);
        style.letters = (uint16_t)format_number(LETTER_FORMATS, bytes, length);
        changed = style_sheet_change(sheet, &style, style.code, &problem);
        style_sheet_release(sheet);
        assert(changed && document_begin(&document));
        count_fixture(&document, "secret", 6);
        assert(make_piece(&mark, "\r\n", 2, 0, (unsigned)format_number(PARAGRAPH_FORMATS, &paragraph_style, 1)));
        assert(pieces_replace(&document, 6, 6, &mark, 1));
        document.main_end = document.length;
        document.shown_sheet = (uint16_t)styles_add(changed);
        assert(document.shown_sheet);
        editor_begin(&editor, &document);
        count_window(&editor, empty, 0, 0, 0);
        editor_free(&editor);
    }
    {
        Document document;
        Editor editor;
        char chunk[5120];
        unsigned offset, block;
        for (offset = 0; offset < sizeof chunk; offset += 5) memcpy(chunk + offset, "word ", 5);
        assert(document_begin(&document));
        for (block = 0; block < 80; ++block) count_fixture(&document, chunk, sizeof chunk);
        editor_begin(&editor, &document);
        count_window(&editor, large, 0, 0, 1);
        count_window(&editor, large, 0, 0, 2);
        memset(chunk, ' ', sizeof chunk);
        while (editor.document.length < 1234567ul) {
            uint32_t left = 1234567ul - editor.document.length;
            count_fixture(&editor.document, chunk, left < sizeof chunk ? (size_t)left : sizeof chunk);
        }
        count_window(&editor, million, 0, 0, 2);
        editor_free(&editor);
    }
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

/* Press real form keys, checking that navigation never adds an undo step. */
static void go_script(Window *window, const uint32_t *keys, size_t count, uint32_t expected) {
    uint32_t done = window->editor->done;
    go_keys = keys; go_key_count = count; go_key_next = 0;
    go_to_command(window);
    if (window->cursor != expected || window->editor->done != done || go_key_next != count) {
        printf("Go To: cursor %lu, expected %lu; keys %lu/%lu\n", (unsigned long)window->cursor,
               (unsigned long)expected, (unsigned long)go_key_next, (unsigned long)count);
        ++wrong;
    }
    go_keys = NULL;
}

/* Exercise empty text, both page engines, bad input, restarts, notes and shared bookmark selection. */
static void check_go_to(void) {
    static const uint32_t empty_page[] = {'p', 9, '1', 13};
    static const uint32_t bad_page[] = {'p', 9, 13, '0', 13, 'q', 13, 27};
    static const uint32_t page_two[] = {'p', 9, '2', 13};
    static const uint32_t last_page[] = {'p', 9, '9', '9', '9', 13};
    static const uint32_t cancelled[] = {'p', 9, '9', '9', '9', 13, 27, 27};
    static const uint32_t section_two[] = {'s', 9, '2', 13};
    static const uint32_t note_one[] = {'f', 9, '1', 13};
    static const uint32_t annotation_two[] = {'a', 9, '2', 13};
    static const uint32_t bookmark[] = {'b', 9, 13};
    static const uint32_t no_bookmark[] = {'b', 9, 13, 27};
    static const uint32_t shortcuts[] = {7, 27, KEY_F5, 27, KEY_ALT + 'e', 'g', 27, 17};
    Document document;
    Editor editor;
    static Window window;
    uint32_t cursor = 0, second_page, second_section, note_first, note_second, annotation;
    size_t link_number;
    if (!document_begin(&document)) { ++wrong; return; }
    editor_begin(&editor, &document);
    memset(&window, 0, sizeof window);
    window.editor = &editor;
    pages_begin(&window.pages, &editor.document);
    go_script(&window, empty_page, sizeof empty_page / sizeof *empty_page, 0);
    go_script(&window, bad_page, sizeof bad_page / sizeof *bad_page, 0);
    go_script(&window, no_bookmark, sizeof no_bookmark / sizeof *no_bookmark, 0);
    if (!layout_begin(&window)) ++wrong;
    else {
        go_script(&window, empty_page, sizeof empty_page / sizeof *empty_page, 0);
        go_script(&window, last_page, sizeof last_page / sizeof *last_page, 0);
        layout_end(&window);
    }
    edit_letter(&editor, &cursor, 'A');
    insert_break(&editor, &cursor, cursor, cursor, BREAK_PAGE);
    second_page = cursor;
    edit_letter(&editor, &cursor, 'B');
    insert_break(&editor, &cursor, cursor, cursor, BREAK_NEXT_PAGE);
    second_section = cursor;
    edit_letter(&editor, &cursor, 'C');
    pages_begin(&window.pages, &editor.document);
    window.cursor = window.anchor = 1;
    window.is_selecting = 1;
    go_script(&window, page_two, sizeof page_two / sizeof *page_two, second_page);
    if (window.top != second_page || window.is_selecting) ++wrong;
    go_script(&window, last_page, sizeof last_page / sizeof *last_page, second_section);
    if (!window.message || !strstr(window.message, "last page")) ++wrong;
    pages_begin(&window.pages, &editor.document);
    cancel_count = 1;
    go_script(&window, cancelled, sizeof cancelled / sizeof *cancelled, second_section);
    cancel_count = 0;
    go_script(&window, section_two, sizeof section_two / sizeof *section_two, second_section);
    if (!layout_begin(&window)) ++wrong;
    else {
        go_script(&window, page_two, sizeof page_two / sizeof *page_two, second_page);
        go_script(&window, last_page, sizeof last_page / sizeof *last_page, second_section);
        cancel_count = 1;
        go_script(&window, cancelled, sizeof cancelled / sizeof *cancelled, second_section);
        cancel_count = 0;
        layout_end(&window);
    }
    cursor = 0;
    insert_note(&editor, &cursor, 1, NULL, " ");
    note_first = 1;
    /* Insert into the next section; both footnotes display 1. */
    second_section = 0;
    for (link_number = 0; link_number < editor.document.link_count; ++link_number)
        if (editor.document.links[link_number].kind == SECTION_END) second_section = editor.document.links[link_number].place;
    insert_note(&editor, &cursor, second_section + 1, NULL, " ");
    note_second = second_section + 1;
    insert_note(&editor, &cursor, note_second + 1, "LC", " ");
    annotation = note_second + 1;
    window.cursor = note_first;
    go_script(&window, note_one, sizeof note_one / sizeof *note_one, note_second);
    go_script(&window, note_one, sizeof note_one / sizeof *note_one, note_first);
    window.cursor = cursor; /* From inside an annotation's text, wrap to the main-text reference. */
    go_script(&window, annotation_two, sizeof annotation_two / sizeof *annotation_two, annotation);
    window.cursor = cursor;
    pages_begin(&window.pages, &editor.document);
    lines_begin(&window.breaker, &editor.document);
    go_script(&window, page_two, sizeof page_two / sizeof *page_two, second_page + 1);
    bookmark_set(&editor, 0, 0, 1, "Start");
    go_script(&window, bookmark, sizeof bookmark / sizeof *bookmark, 1);
    if (!window.is_selecting || window.anchor != 0) ++wrong;
    pages_free(&window.pages);
    memory_free(window.rows);
    lines_remember(NULL);
    /* Run the top-level bindings too, so a working dialog cannot hide a missing menu or key. */
    edit_saved(&editor);
    go_keys = shortcuts; go_key_count = sizeof shortcuts / sizeof *shortcuts; go_key_next = 0;
    shortcut_script = 1;
    window_run(&editor, "", NULL);
    shortcut_script = 0;
    go_keys = NULL;
    editor_free(&editor);
}

/* Runs the window with some keys, on an empty stack of paper. */
static void print_script(Editor *editor, const uint32_t *keys, size_t count) {
    go_keys = keys; go_key_count = count; go_key_next = 0;
    printed_count = 0;
    window_run(editor, "", NULL);
    if (go_key_next != count) { printf("print: %d of %d keys used\n", (int)go_key_next, (int)count); ++wrong; }
    go_keys = NULL;
}

/* Prints to printers of Linux or Windows: the same bytes as at a port, or drawn pages; and nothing at all where that can't be right. */
static void check_queues(Editor *editor, const uint8_t *right, size_t length) {
    static const uint32_t plain[] = {KEY_ALT + 'f', 'p', 13, 17}, twice[] = {KEY_ALT + 'f', 'p', 9, '2', 13, 17};
    static const uint32_t lost[] = {KEY_ALT + 'f', 'p', 'l', 13, 13, 17}, odd[] = {KEY_ALT + 'f', 'p', 'o', 13, 27, 17}, odd_plain[] = {KEY_ALT + 'f', 'p', 'o', 13, 17};
    static const uint32_t this_page[] = {KEY_ALT + 'f', 'p', 9, '3', 9, 't', 13, 17};
    static const uint32_t no_letters[] = {KEY_ALT + 'f', 'p', 9, 9, 9, 9, 9, 9, 9, 13, 17}; /* The seventh is Cancel only without Letters and Bold. */
    static const uint32_t no_page[] = {KEY_ALT + 'f', 'p', 9, 9, 9, '9', '9', '9', 13, 13, 17};
#define QUEUE(keys, jobs) queue_jobs = 0; print_script(editor, keys, sizeof keys / sizeof *keys); \
    if (queue_jobs != jobs) { printf("queue: %d jobs for %s\n", queue_jobs, #keys); ++wrong; }
    queues_there = 3;
    QUEUE(plain, 1)
    if (queue_pdf || queue_copies != 1 || printed_count != length || memcmp(right, printed, length)) { puts("queue: other bytes than at a port"); ++wrong; }
    QUEUE(twice, 1)
    if (queue_copies != 2 || printed_count != length) { puts("queue: not two copies in one job"); ++wrong; }
    QUEUE(odd_plain, 1) /* Plain text is just what it takes. */
    QUEUE(lost, 1)
    assert(!printer_begin("ep") && !printer_choose("pdf.epf"));
    QUEUE(plain, 1)
    if (!queue_pdf || queue_first != 1 || queue_last < 1 || queue_copies != 1) { puts("queue: not all pages drawn"); ++wrong; }
    QUEUE(this_page, 1)
    if (!queue_pdf || queue_first != 1 || queue_last != 1 || queue_copies != 3) { puts("queue: not this page three times"); ++wrong; }
    QUEUE(odd, 0)
    QUEUE(no_page, 0)
    QUEUE(no_letters, 0)
    if (strcmp(printer_file(), "pdf.epf")) { puts("queue: another printer is chosen now"); ++wrong; }
    queues_there = 0;
    printer_end();
}

/* Prints to the made-up printer: with troubles that pass nothing may be missing or come twice, and Esc must end one that doesn't pass. */
static void check_printing(Editor *editor) {
    static const uint32_t plain[] = {KEY_ALT + 'f', 'p', 13, 17};
    static const uint32_t off_first[] = {KEY_ALT + 'f', 'p', 13, 13, 13, 17};
    static const uint32_t twice[] = {KEY_ALT + 'f', 'p', 9, '2', 13, 17};
    static const uint32_t gives_up[] = {KEY_ALT + 'f', 'p', 13, 27, 13, 17};
    static const uint32_t no_feed[] = {KEY_ALT + 'f', 'p', 13, 27, 'n', 17};
    static const uint32_t first_serial[] = {KEY_ALT + 'f', 'p', 'c', 13, 13, 17};
    static const uint32_t serial_button[] = {KEY_ALT + 'f', 'p', 'c', KEY_ALT + 's', '1', '1', KEY_ALT + 'd', '7', KEY_ALT + 'p', 'o', KEY_ALT + 'b', '2',
                                             KEY_ALT + 'w', 'x', 13, 13, 'a', 17};
    static const uint32_t mouse_there[] = {KEY_ALT + 'f', 'p', 'c', 13, 27, 17}, mouse_taken[] = {KEY_ALT + 'f', 'p', 'c', 13, 'u', 17};
    static const uint32_t no_serial[] = {KEY_ALT + 'f', 'p', KEY_ALT + 's', 27, 17};
    uint8_t *right;
    size_t length;
#define PRINT(keys) print_script(editor, keys, sizeof keys / sizeof *keys)
    PRINT(plain);
    length = printed_count;
    assert(length > 400 && printed[length - 1] == '\f');
    right = malloc(length);
    memcpy(right, printed, length);
    start_trouble = 2; trouble_at = 300; trouble_polls = 50; refuses_some = 1;
    PRINT(off_first);
    if (printed_count != length || memcmp(right, printed, length)) { puts("print: troubles changed what was sent"); ++wrong; }
    refuses_some = 0;
    PRINT(twice);
    if (printed_count != 2 * length || memcmp(right, printed, length) || memcmp(right, printed + length, length)) { puts("print: not two copies"); ++wrong; }
    trouble_at = 0;
    PRINT(first_serial);
    if (printed_count != length || memcmp(right, printed, length) || serial_seen.speed != 9600 || serial_seen.data_bits != 8 ||
        serial_seen.stop_bits != 1 || serial_seen.parity != PARITY_NONE || serial_seen.has_xon) { puts("print: COM1 at first"); ++wrong; }
    is_held = 1;
    PRINT(serial_button);
    if (printed_count != length || memcmp(right, printed, length) || is_held || serial_seen.speed != 1200 || serial_seen.data_bits != 7 ||
        serial_seen.stop_bits != 2 || serial_seen.parity != PARITY_ODD || !serial_seen.has_xon) { puts("print: COM1 as chosen"); ++wrong; }
    is_other_program = 1;
    PRINT(mouse_there);
    if (printed_count) { puts("print: took the mouse's port"); ++wrong; }
    PRINT(mouse_taken);
    if (printed_count != length) { puts("print: didn't take the port"); ++wrong; }
    is_other_program = 0;
    PRINT(no_serial);
    if (printed_count) { puts("print: LPT1 as a serial port"); ++wrong; }
    cancel_count = 1; trouble_at = 300; trouble_polls = 12;
    PRINT(gives_up);
    if (printed_count != 302 || memcmp(right, printed, 300) || memcmp(printed + 300, "\r\f", 2)) { printf("print: %d bytes after Esc\n", (int)printed_count); ++wrong; }
    trouble_polls = 12;
    PRINT(no_feed);
    if (printed_count != 300) { printf("print: %d bytes after Esc without a form feed\n", (int)printed_count); ++wrong; }
    cancel_count = 0; trouble_at = 0; trouble_polls = 0;
    assert(begun == ended);
    check_queues(editor, right, length);
    free(right);
}

/* Change, Ignore, Cancel and Undo through the real window; then remove only this fixture's list and inspect the grey menu. */
static void check_spelling_box(const char *folder) {
    static const uint32_t keys[] = {KEY_F7, 1, 't', 'h', 'e', 13, KEY_ALT + 'i', 27, 26, 17};
    static const uint32_t missing[] = {KEY_ALT + 'u', 's', 27, KEY_F7, 17};
    static const uint32_t clicks[] = {KEY_F7, 'a', 'l', 'o', 't', KEY_MOUSE, KEY_MOUSE, ' ', 13,
                                      KEY_MOUSE, KEY_MOUSE, KEY_MOUSE, KEY_MOUSE, KEY_MOUSE, KEY_MOUSE, 17, 'd'};
    Document document;
    Editor editor;
    TextReader reader;
    uint32_t cursor = 0;
    size_t number;
    char program[PATH_ROOM], list[PATH_ROOM], away[PATH_ROOM];
    strcpy(program, folder); strcat(program, "/ep");
    assert(settings_begin(program));
    assert(!printer_begin(program));
    assert(spelling_available());
    assert(document_begin(&document)); editor_begin(&editor, &document);
    for (number = 0; number < strlen("teh qzxv blarg"); ++number)
        assert(edit_letter(&editor, &cursor, (uint8_t)"teh qzxv blarg"[number]) == EDIT_DONE);
    edit_saved(&editor);
    checked_document = &editor.document;
    spelling_script = 1;
    go_keys = keys; go_key_next = 0; go_key_count = sizeof keys / sizeof *keys;
    window_run(&editor, "", NULL);
    assert(go_key_next == go_key_count && !edit_unsaved(&editor));
    reader_begin(&reader, &editor.document, 0);
    for (number = 0; number < strlen("teh qzxv blarg"); ++number)
        assert(text_byte(&reader, (uint32_t)number) == (uint8_t)"teh qzxv blarg"[number]);
    editor_free(&editor); /* Now "alot" twice: typed with a click in between, and chosen from the end of the list. */
    assert(document_begin(&document)); editor_begin(&editor, &document);
    for (cursor = 0, number = 0; number < 9; ++number)
        assert(edit_letter(&editor, &cursor, (uint8_t)"alot alot"[number]) == EDIT_DONE);
    checked_document = &editor.document;
    spelling_script = 3; spelling_step = 0;
    go_keys = clicks; go_key_next = 0; go_key_count = sizeof clicks / sizeof *clicks;
    window_run(&editor, "", NULL);
    assert(go_key_next == go_key_count);
    reader_begin(&reader, &editor.document, 0);
    for (number = 0; number < 10; ++number) assert(text_byte(&reader, (uint32_t)number) == (uint8_t)"a lot aloe"[number]);
    edit_saved(&editor); /* Else the next part is asked about it at the end. */
    printer_beside("words/american.lex", list, sizeof list);
    strcpy(away, list); strcat(away, ".away");
    assert(!rename(list, away));
    assert(!spelling_available());
    spelling_script = 2;
    go_keys = missing; go_key_next = 0; go_key_count = sizeof missing / sizeof *missing;
    window_run(&editor, "", NULL);
    assert(go_key_next == go_key_count);
    assert(!rename(away, list));
    spelling_script = 0; go_keys = NULL;
    editor_free(&editor); printer_end(); settings_end();
}

/* Open storage and a sample, then run scripted navigation or random editing checks. */
/* Opens a sample and checks redraws, or runs the deterministic preview and Word Count cases. */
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
    if (argument_count > 4 && !strcmp(arguments[4], "hidden")) view_settings.hidden_text = 0;
    if (argument_count > 3) { keys_wanted = atol(arguments[3]); finds_words = 0; }
    srand(argument_count > 2 ? (unsigned)atoi(arguments[2]) : 7);
    document.cannot_save = NULL; /* Else a box about it would be the first thing on the screen. */
    editor_begin(&editor, &document);
    checked_document = &editor.document;
    if (argument_count > 2 && !strcmp(arguments[2], "goto")) {
        check_go_to();
        keys_wanted = 0;
    } else if (argument_count > 2 && !strcmp(arguments[2], "print")) {
        check_printing(&editor);
        keys_wanted = 0;
    } else if (argument_count > 3 && !strcmp(arguments[2], "spelling")) {
        check_spelling_box(arguments[3]);
        keys_wanted = 0;
    } else if (argument_count > 2 && !strcmp(arguments[2], "word-count")) {
        check_word_count();
        keys_wanted = 0;
    } else if (argument_count > 2 && (!strcmp(arguments[2], "hidden-keys") || !strcmp(arguments[2], "hidden-layout-keys") ||
        !strcmp(arguments[2], "all-hidden-keys") || !strcmp(arguments[2], "all-hidden-layout-keys") ||
        !strcmp(arguments[2], "hidden-cancel") || !strcmp(arguments[2], "hidden-layout-cancel"))) {
        uint32_t cursor = 0;
        int number, values[MOST_PROPERTIES];
        editor_free(&editor); assert(document_begin(&document)); editor_begin(&editor, &document);
        hidden_script = strstr(arguments[2], "cancel") ? 3 : !strncmp(arguments[2], "all-", 4) ? 2 : 1;
        for (number = 0; number < (hidden_script == 3 ? HIDDEN_PROGRESS_STEP * 3 : 8); ++number)
            assert(edit_letter(&editor, &cursor, hidden_script == 3 ? 'a' : (uint8_t)"asecretb"[number]) == EDIT_DONE);
        for (number = 0; number < MOST_PROPERTIES; ++number) values[number] = MIXED;
        values[HIDDEN] = 1;
        assert(edit_format_letters(&editor, cursor, hidden_script >= 2 ? 0 : 1, hidden_script >= 2 ? cursor : 7, values) == EDIT_DONE);
        checked_document = &editor.document;
        view_settings.hidden_text = 0; view_settings.layout = strstr(arguments[2], "layout") != NULL;
        window_run(&editor, "", NULL);
        assert(hidden_script_step >= (hidden_script == 3 ? 2 : hidden_script == 2 ? 14 : 25)); hidden_script = 0; keys_wanted = hidden_script_step;
    } else if (argument_count > 2 && !strcmp(arguments[2], "preview")) {
        wrong = check_text_preview(&editor);
        keys_wanted = 0;
    } else window_run(&editor, arguments[1], NULL);
    editor_free(&editor);
    clipping_free();
    settings_end(); /* It keeps the message that Layout view couldn't be remembered. */
    styles_close(); /* The inherited-hidden-text fixture registers an immutable sheet. */
    formats_close();
    store_close();
    free(printed);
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
int screen_close_wanted(void) { return 0; }
void screen_paper_columns(int count) { (void)count; }
/* Every look at it takes long, so that the box for long jobs appears. */
uint32_t screen_time(void) {
    static uint32_t ticks;
    return ticks += 5;
}
unsigned screen_ticks(void) {
    static unsigned ticks;
    return ticks += (unsigned)rand() % 3;
}
