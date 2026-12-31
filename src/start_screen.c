/* Shows the start screen: a typewriter with the program's name on its sheet of paper, and whose work it is.
 * NOTICE asks for the author's name here, and Open Watcom's license for the last two lines. */
#include "start_screen.h"
#include "screen.h"

#include <string.h>

enum { BOX_WIDTH = 62, PAPER_LINES = 3, PAPER_WIDTH = 20 };

static const char *const lines[] = {
    "",
    "┌────────────────────┐",
    "│                    │",
    "│                    │",
    "│                    │",
    "▐█▌══╧════════════════════╧══▐█▌",
    "┌──┴────────────────────┴──┐",
    "│  ▄ ▄ ▄ ▄ ▄ ▄ ▄ ▄ ▄ ▄ ▄   │",
    "┌┘   ▄ ▄ ▄ ▄ ▄ ▄ ▄ ▄ ▄ ▄    └┐",
    "│       ▀▀▀▀▀▀▀▀▀▀▀▀▀▀       │",
    "└────────────────────────────┘",
    "",
    "Copyright (C) 2026 ZeroBaud",
    "Original author: ZeroBaud",
    "Free software under the GNU GPL, version 3 or later",
    "There is NO WARRANTY",
    "",
    "Portions Copyright (C) Open Watcom Contributors",
    "and Sybase, Inc."
};
enum { LINES = sizeof lines / sizeof *lines, BOX_HEIGHT = LINES + 2, PAPER_ROW = 3 };
static const char *const paper[PAPER_LINES] = {"Electric Platen", PROGRAM_VERSION, PROGRAM_BUILD};

/* The columns that a UTF-8 text takes. */
static int text_width(const char *text) {
    int width = 0;
    for (; *text; ++text) width += ((unsigned char)*text & 0xC0) != 0x80;
    return width;
}

/* Writes a text in the middle of a stretch of columns. */
static void write_centered(int row, int column, int width, const char *text, Colors colors) {
    screen_write(row, column + (width - text_width(text)) / 2, text, strlen(text), colors);
}

/* Draws one row of the frame: its two corners or sides and what is between them. */
static void draw_frame_row(int row, int column, uint32_t left, uint32_t middle, uint32_t right) {
    const Colors colors = color_for(COLOR_PAGE);
    screen_letter(row, column, left, colors);
    screen_fill(row, column + 1, BOX_WIDTH - 2, middle, colors);
    screen_letter(row, column + BOX_WIDTH - 1, right, colors);
}

/* Draws the box in the middle of an empty screen. */
static void draw_box(int clears_screen) {
    int height, width, row, top, left, number;
    screen_size(&height, &width);
    top = (height - BOX_HEIGHT) / 2;
    left = (width - BOX_WIDTH) / 2;
    if (clears_screen) for (row = 0; row < height; ++row) screen_fill(row, 0, width, ' ', color_for(COLOR_SHADOW));
    draw_frame_row(top, left, 0x2554, 0x2550, 0x2557);
    for (number = 0; number < LINES; ++number) {
        draw_frame_row(top + 1 + number, left, 0x2551, ' ', 0x2551);
        write_centered(top + 1 + number, left, BOX_WIDTH, lines[number], color_for(COLOR_PAGE));
    }
    draw_frame_row(top + BOX_HEIGHT - 1, left, 0x255A, 0x2550, 0x255D);
    for (number = 0; number < PAPER_LINES; ++number) {
        const int column = left + (BOX_WIDTH - PAPER_WIDTH) / 2;
        screen_fill(top + PAPER_ROW + number, column, PAPER_WIDTH, ' ', color_for(COLOR_FIELD));
        write_centered(top + PAPER_ROW + number, column, PAPER_WIDTH, paper[number], color_for(COLOR_FIELD));
    }
    screen_cursor(-1, 0);
    screen_show();
}

void start_screen_show(void) {
    enum { TENTHS = 30 };
    do draw_box(1);
    while (screen_key_within(TENTHS) && screen_key() == KEY_RESIZED);
}

/* Reuse the start-up artwork without its timeout or the empty-screen backdrop. */
void about_show(void) {
    uint32_t key;
    do { draw_box(0); key = screen_key(); } while (key == KEY_RESIZED);
}
