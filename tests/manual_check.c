/* Checks Help > Manual with a screen of its own: that every topic of the contents can be read, that search, index, links and Back lead to the right pages, that no key or click leaves the
   screen or the file, and that a damaged file does no harm. Arguments: the manual's file, and a name for a damaged copy. */
#include "../src/manual_view.h"
#include "../src/dialog.h"
#include "../src/memory.h"
#include "../src/printer.h"
#include "../src/store.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MOST_ROWS = 60, MOST_COLUMNS = 200 };
static const char *manual_path;
static int rows = 25, width = 80, keys_left, topic;
static uint32_t shown[MOST_ROWS][MOST_COLUMNS];
static unsigned char bytes[200000]; /* The manual's file. */
static int topics;
static enum { TOPICS, SEARCH, RANDOM } script;

void printer_beside(const char *name, char *path, size_t room) { assert(!strcmp(name, "ep.hlp") && strlen(manual_path) < room); strcpy(path, manual_path); }
void screen_size(int *height, int *columns) { *height = rows; *columns = width; }
void screen_cursor(int row, int column) { (void)row; (void)column; }
void screen_show(void) {}
void screen_shade(int row, int column, int count, int percent) { (void)row; (void)column; (void)count; (void)percent; }
void screen_recolor(int row, int column, int count, Colors colors) { (void)row; (void)column; (void)count; (void)colors; }
int screen_key_waiting(void) { return 0; }
void screen_letter(int row, int column, uint32_t letter, Colors colors) {
    (void)colors;
    assert(row >= 0 && row < rows && column >= 0);
    if (column < width) shown[row][column] = letter;
}
void screen_fill(int row, int column, int count, uint32_t letter, Colors colors) { while (count-- > 0) screen_letter(row, column++, letter, colors); }
void screen_write(int row, int column, const char *text, size_t length, Colors colors) {
    while (length) {
        size_t bytes = 1;
        while (bytes < length && (text[bytes] & 0xC0) == 0x80) ++bytes;
        assert((unsigned char)*text >= 32 || script == RANDOM); /* No mark for a look may come here. */
        screen_letter(row, column++, bytes > 1 ? 0x2500 : (uint8_t)*text, colors);
        text += bytes;
        length -= bytes;
    }
}

/* The usual letters of a row without the spaces around them. The scroll bar isn't a part of it. */
static void row_text(int row, char *text) {
    int column, length = 0;
    for (column = 0; column < width - 1; ++column) if (length || shown[row][column] != ' ') text[length++] = shown[row][column] < 128 ? (char)shown[row][column] : '#';
    while (length && text[length - 1] == ' ') --length;
    text[length] = 0;
}

/* 1 if a text is on the screen. */
static int is_shown(const char *wanted) {
    char text[MOST_COLUMNS];
    int row;
    for (row = 1; row < rows - 1; ++row) { row_text(row, text); if (strstr(text, wanted)) return 1; }
    return 0;
}

/* Goes through the contents with Down, opens each chapter and topic with Enter, and looks for its title on the page. */
static uint32_t topic_key(void) {
    static enum { MOVE, OPEN, LOOK, LEAVE } step = OPEN;
    const char *title = (const char *)bytes + MANUAL_HEAD + topic * MANUAL_TOPIC + 4;
    const int is_chapter = !title[-2] && topic + 1 < topics && title[MANUAL_TOPIC - 2];
    if (step == LEAVE) return 27;
    if (step == LOOK) {
        char text[MOST_COLUMNS];
        row_text(1, text); /* The heading: the chapter, if there is one, and the topic. */
        if (strlen(text) < strlen(title) || strcmp(text + strlen(text) - strlen(title), title) || (title[-2] && !strstr(text, ". "))) { printf("\"%s\" was chosen, but \"%s\" is shown.\n", title, text); exit(1); }
        step = topic + 1 < topics ? MOVE : LEAVE;
        return KEY_ALT + 'c'; /* In the index a letter alone jumps. */
    }
    if (step == MOVE) { ++topic; step = OPEN; return KEY_DOWN; }
    if (!is_shown(title)) { printf("\"%s\" isn't in the contents.\n", title); exit(1); }
    if (!is_chapter) { step = LOOK; return 13; }
    step = MOVE;
    return topic ? 13 : KEY_RIGHT; /* The first chapter is open at the beginning. */
}

/* Searches, reads what was found, goes back, jumps in the index, follows a link there, and closes. */
static uint32_t search_key(void) {
    static const char typed[] = "SUPERscript  points";
    static int step;
    const int at = step++, after = at - (int)sizeof typed;
    if (!at) return 6; /* Ctrl+F */
    if (after < 0) return (uint8_t)typed[at - 1];
    switch (after) {
    case 0: return 13;
    case 1: assert(is_shown("Other looks for letters")); return 13;
    case 2: assert(is_shown("raises the letters")); return 8;
    case 3: assert(is_shown("Other looks for letters") && !is_shown("raises the letters")); return 'i';
    case 4: assert(is_shown("About Electric Platen")); return 'x';
    case 5: assert(is_shown("XON/XOFF: Set up a serial printer")); return 13;
    case 6: assert(is_shown("Printer says wait")); return KEY_RIGHT;
    case 7: assert(is_shown("If the printer doesn't print")); return 'b';
    case 8: assert(is_shown("XON/XOFF: Set up a serial printer")); return 27;
    case 9: assert(is_shown("Other looks for letters")); return 6;
    /* "Bold" leads to a page whose last line is a link under "See also": first with Down, then with a click. */
    case 10: return 'b';
    case 11: return 'o';
    case 12: return 'l';
    case 13: return 'd';
    case 14: return 13;
    case 15: assert(is_shown("Bold, italic and underline")); return 13;
    case 16: assert(is_shown("See also") && is_shown("# Other looks for letters")); return KEY_DOWN;
    case 17: return 13;
    case 18: assert(is_shown("Superscript raises")); return 8;
    case 19:
        assert(is_shown("See also"));
        mouse.kind = MOUSE_PRESS;
        mouse.button = 1;
        mouse.double_click = 0;
        for (mouse.row = rows - 2; mouse.row; --mouse.row) { char text[MOST_COLUMNS]; row_text(mouse.row, text); if (!strcmp(text, "# Other looks for letters")) break; }
        mouse.column = 10;
        return KEY_MOUSE;
    case 20: assert(is_shown("Superscript raises")); return 27;
    case 21: assert(is_shown("See also")); return 27;
    case 22: assert(is_shown("Bold, italic and underline") && !is_shown("See also")); return 27;
    }
    assert(after == 23 && is_shown("13. Reference")); /* Only now Esc closes the manual. */
    return 27;
}

/* Any key or click, and now and then another size of the screen. */
static uint32_t random_key(void) {
    static const uint32_t keys[] = {KEY_UP, KEY_DOWN, KEY_PAGE_UP, KEY_PAGE_DOWN, KEY_HOME, KEY_END, 13, 13, 13, 'c', 'I', ' ', 'x', 'e', 9, 9, KEY_SHIFT + 9, 8, KEY_F3, KEY_RIGHT, KEY_ALT + 'c', KEY_MOUSE, KEY_MOUSE, KEY_MOUSE, KEY_LEFT, KEY_LEFT};
    if (keys_left-- <= 0) return 27; /* More than once: Esc goes back until the contents are reached. */
    if (rand() % 60 == 0) return 6; /* Searching reads the whole file, so not too often. */
    if (rand() % 50 == 0) { rows = 25 + rand() % 30; width = 80 + rand() % 100; return KEY_RESIZED; }
    mouse.kind = rand() % 5;
    mouse.button = mouse.kind < 3;
    mouse.row = rand() % 4 ? rand() % rows : 0;
    mouse.column = rand() % 3 ? width - 1 : rand() % width;
    return keys[(size_t)rand() % (sizeof keys / sizeof *keys)];
}
uint32_t screen_key(void) { return script == TOPICS ? topic_key() : script == SEARCH ? search_key() : random_key(); }

int main(int count, char **arguments) {
    size_t length;
    FILE *file;
    int round;
    if (count != 3 || !store_open(16)) return 2;
    file = fopen(arguments[1], "rb");
    if (!file) return 2;
    length = fread(bytes, 1, sizeof bytes, file);
    fclose(file);
    topics = bytes[4] | bytes[5] << 8;
    manual_path = arguments[1];
    script = TOPICS;
    assert(manual_show() && topic == topics - 1);
    script = SEARCH;
    assert(manual_show());
    script = RANDOM;
    srand(7);
    for (round = 0; round < 20; ++round) { keys_left = 200; assert(manual_show()); }
    manual_path = arguments[2];
    for (round = 0; round < 150; ++round) {
        const size_t wanted = rand() % 3 ? length : (size_t)rand() % length;
        int number;
        file = fopen(manual_path, "wb");
        assert(file);
        fwrite(bytes, 1, wanted, file);
        for (number = rand() % 20; number; --number) {
            fseek(file, rand() % (rand() % 2 ? 8 : 7000), SEEK_SET);
            putc(rand() & 255, file);
        }
        fclose(file);
        keys_left = 30;
        manual_show();
    }
    manual_path = "there-is-no-such-file";
    assert(!manual_show());
    store_close();
    if (memory_in_use()) return 3;
    puts("same");
    return 0;
}
