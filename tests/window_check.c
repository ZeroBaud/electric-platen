/* The window redraws only what it thinks has changed. This presses random keys on a made-up screen
 * and compares every result with a complete redraw, which a change of the screen's height causes. */
#include "memory.h"
#include "screen.h"
#include "window.h"
#include "word_file.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { HEIGHT = 25, WIDTH = 80, KEYS = 6000 };
static struct { uint32_t letter; uint8_t colors; } cells[HEIGHT + 1][WIDTH], remembered[HEIGHT + 1][WIDTH];
static int height = HEIGHT, step, keys_pressed, wrong;
static int cursor_row, cursor_column, remembered_row, remembered_column;
static uint32_t last_key;

int screen_open(void) { return 1; }
void screen_close(void) {}
void screen_show(void) {}
void screen_size(int *rows, int *columns) { *rows = height; *columns = WIDTH; }
void screen_cursor(int row, int column) { cursor_row = row; cursor_column = column; }
void screen_letter(int row, int column, uint32_t letter, uint8_t colors) {
    if (row < 0 || row >= height || column < 0 || column >= WIDTH) return;
    cells[row][column].letter = letter;
    cells[row][column].colors = colors;
}
void screen_fill(int row, int column, int count, uint32_t letter, uint8_t colors) {
    while (count-- > 0) screen_letter(row, column++, letter, colors);
}
void screen_write(int row, int column, const char *text, size_t length, uint8_t colors) {
    size_t place, size;
    for (place = 0; place < length; place += size) screen_letter(row, column++, letter_at(text, length, place, &size), colors);
}

/* Mix clipboard keys into ordinary edits, especially after extending a selection. */
static uint32_t random_key(void) {
    static const uint32_t others[] = {KEY_UP, KEY_DOWN, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_HOME, KEY_END, KEY_PAGE_UP,
                                      KEY_PAGE_DOWN, KEY_CONTROL_HOME, KEY_CONTROL_END, KEY_SHIFT + KEY_UP, KEY_SHIFT + KEY_DOWN,
                                      KEY_SHIFT + KEY_LEFT, KEY_SHIFT + KEY_RIGHT, KEY_SHIFT + KEY_HOME,
                                      KEY_SHIFT + KEY_END, KEY_SHIFT + KEY_PAGE_UP, KEY_SHIFT + KEY_PAGE_DOWN,
                                      KEY_SHIFT + KEY_CONTROL_HOME, KEY_SHIFT + KEY_CONTROL_END,
                                      2, 21, 13, 9, 25, 26, 26, 24, 3, 22};
    const int choice = rand() % 100;
    if (last_key >= KEY_SHIFT + KEY_UP && last_key <= KEY_SHIFT + KEY_CONTROL_END && choice < 35) {
        static const uint32_t after_selection[] = {24, 3, 22, 8, KEY_DELETE, 13, 9, 'a'};
        return after_selection[(size_t)rand() % (sizeof after_selection / sizeof *after_selection)];
    }
    if (rand() % 1000 == 0) return 1; /* Select All rarely, so most edits keep a substantial document. */
    if (choice < 45) return (uint32_t)('a' + rand() % 26);
    if (choice < 58) return ' ';
    if (choice < 68) return 8;
    if (choice < 78) return KEY_DELETE;
    return others[(size_t)rand() % (sizeof others / sizeof *others)];
}

/* Compares the screen, but not the bottom line, which shows messages only once. */
static void compare_screens(void) {
    if (memcmp(cells, remembered, sizeof cells[0] * (HEIGHT - 1)) == 0 &&
        cursor_row == remembered_row && cursor_column == remembered_column) return;
    if (!wrong++) printf("wrong after key %d (%lx)\n", keys_pressed, (unsigned long)last_key);
}

/* A random key, then two changes of height, over and over. */
uint32_t screen_key(void) {
    if (step == 2) compare_screens();
    if (step == 0 || step == 2) {
        if (keys_pressed == KEYS) return keys_pressed++, 17; /* Ctrl+Q */
        if (keys_pressed > KEYS) return 'n';
        ++keys_pressed;
        step = 3;
        return last_key = random_key();
    }
    if (step == 3) {
        memcpy(remembered, cells, sizeof cells);
        remembered_row = cursor_row;
        remembered_column = cursor_column;
        height = HEIGHT + 1;
        step = 1;
    } else {
        height = HEIGHT;
        step = 2;
    }
    return KEY_RESIZED;
}

int main(int argument_count, char **arguments) {
    Document document;
    Editor editor;
    const char *problem;
    if (argument_count < 2 || !word_read(&document, arguments[1], &problem)) return 1;
    srand(argument_count > 2 ? (unsigned)atoi(arguments[2]) : 7);
    editor_begin(&editor, &document);
    window_run(&editor, arguments[1]);
    editor_free(&editor);
    printf("%s: %d keys, %d screens wrong\n", arguments[1], KEYS, wrong);
    return wrong || memory_in_use();
}
