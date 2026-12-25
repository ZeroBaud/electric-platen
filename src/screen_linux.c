#ifndef _XOPEN_SOURCE
#define _XOPEN_SOURCE 700
#endif
#include <ncursesw/curses.h>
#include <locale.h>
#include <limits.h>
#include <wchar.h>
/* Capture curses keys before the shared interface declares its own names. */
enum { TERMINAL_UP = KEY_UP, TERMINAL_DOWN = KEY_DOWN,
       TERMINAL_LEFT = KEY_LEFT, TERMINAL_RIGHT = KEY_RIGHT,
       TERMINAL_HOME = KEY_HOME, TERMINAL_END = KEY_END,
       TERMINAL_PAGE_UP = KEY_PPAGE, TERMINAL_PAGE_DOWN = KEY_NPAGE,
       TERMINAL_RESIZED = KEY_RESIZE, TERMINAL_DELETE = KEY_DC,
       TERMINAL_F10 = KEY_F(10), TERMINAL_BACK_TAB = KEY_BTAB,
       TERMINAL_SHIFT_LEFT = KEY_SLEFT, TERMINAL_SHIFT_RIGHT = KEY_SRIGHT,
       TERMINAL_SHIFT_HOME = KEY_SHOME, TERMINAL_SHIFT_END = KEY_SEND,
       TERMINAL_CONTROL_HOME = 0x600, TERMINAL_CONTROL_END,
       TERMINAL_SHIFT_UP, TERMINAL_SHIFT_DOWN, TERMINAL_SHIFT_PAGE_UP, TERMINAL_SHIFT_PAGE_DOWN,
       TERMINAL_SHIFT_CONTROL_HOME, TERMINAL_SHIFT_CONTROL_END };
#undef KEY_UP
#undef KEY_DOWN
#undef KEY_LEFT
#undef KEY_RIGHT
#undef KEY_HOME
#undef KEY_END
#undef COLORS
#include "screen.h"
#include "document.h"

static SCREEN *terminal;
static int opened, saved_cursor = ERR, color_count;
/* PC color order differs from the terminal's ANSI order. */
static const short terminal_colors[16] = {
    0, 4, 2, 6, 1, 5, 3, 7, 8, 12, 10, 14, 9, 13, 11, 15
};

/* Start curses, retaining the terminal settings for endwin to restore. */
int screen_open(void)
{
    int foreground, background;
    if (opened) return 1;
    setlocale(LC_CTYPE, "");
    terminal = newterm(NULL, stdout, stdin);
    if (!terminal) return 0;
    opened = 1;
    if (raw() == ERR || noecho() == ERR || keypad(stdscr, TRUE) == ERR) {
        screen_close();
        return 0;
    }
    set_escdelay(25); /* A lone Escape must not wait for curses' one-second default. */
    saved_cursor = curs_set(0);
    color_count = 0;
    if (has_colors() && start_color() != ERR) {
        int available = tigetnum("colors");
        if (available >= 16 && COLOR_PAIRS >= 257) color_count = 16;
        else if (available >= 8 && COLOR_PAIRS >= 65) color_count = 8;
        for (background = 0; background < color_count; ++background)
            for (foreground = 0; foreground < color_count; ++foreground)
                init_pair((short)(1 + background * color_count + foreground),
                          terminal_colors[foreground], terminal_colors[background]);
    }
    define_key("\033[A", TERMINAL_UP);
    define_key("\033[B", TERMINAL_DOWN);
    define_key("\033[C", TERMINAL_RIGHT);
    define_key("\033[D", TERMINAL_LEFT);
    define_key("\033[1;2A", TERMINAL_SHIFT_UP);
    define_key("\033[1;2B", TERMINAL_SHIFT_DOWN);
    define_key("\033[1;2C", TERMINAL_SHIFT_RIGHT);
    define_key("\033[1;2D", TERMINAL_SHIFT_LEFT);
    define_key("\033[1;2H", TERMINAL_SHIFT_HOME);
    define_key("\033[1;2F", TERMINAL_SHIFT_END);
    define_key("\033[5;2~", TERMINAL_SHIFT_PAGE_UP);
    define_key("\033[6;2~", TERMINAL_SHIFT_PAGE_DOWN);
    define_key("\033[1;6H", TERMINAL_SHIFT_CONTROL_HOME);
    define_key("\033[1;6F", TERMINAL_SHIFT_CONTROL_END);
    /* Common xterm forms and terminfo's control-modified Home and End. */
    define_key("\033[1;5H", TERMINAL_CONTROL_HOME);
    define_key("\033[1;5F", TERMINAL_CONTROL_END);
    define_key("\033[7;5~", TERMINAL_CONTROL_HOME);
    define_key("\033[8;5~", TERMINAL_CONTROL_END);
    {
        char *sequence = tigetstr("kHOM5");
        if (sequence && sequence != (char *)-1) define_key(sequence, TERMINAL_CONTROL_HOME);
        sequence = tigetstr("kEND5");
        if (sequence && sequence != (char *)-1) define_key(sequence, TERMINAL_CONTROL_END);
    }
    return 1;
}

/* Restore keyboard modes, the saved cursor visibility and the prior screen. */
void screen_close(void)
{
    if (!opened) return;
    if (saved_cursor != ERR) curs_set(saved_cursor);
    endwin();
    delscreen(terminal);
    terminal = NULL;
    opened = 0;
}

/* Curses updates these dimensions when wget_wch reports a resize. */
void screen_size(int *rows, int *columns)
{
    if (opened) getmaxyx(stdscr, *rows, *columns);
    else { *rows = 0; *columns = 0; }
}

/* Draw one cell, substituting for letters that cannot occupy a single cell. */
void screen_letter(int row, int column, uint32_t letter, uint8_t colors)
{
    int rows, columns, foreground = colors & 15, background = colors >> 4;
    attr_t attributes = A_NORMAL;
    short pair = 0;
    wchar_t text[2];
    cchar_t cell;
    screen_size(&rows, &columns);
    if (row < 0 || row >= rows || column < 0 || column >= columns) return;
    text[0] = letter <= (uint32_t)WCHAR_MAX ? (wchar_t)letter : L'?';
    if (wcwidth(text[0]) != 1) text[0] = L'?';
    text[1] = 0;
    if (color_count) {
        pair = (short)(1 + (background % color_count) * color_count + foreground % color_count);
        if (color_count == 8 && foreground >= 8) attributes |= A_BOLD;
    } else {
        if (foreground >= 8) attributes |= A_BOLD;
        if (background == LIGHT_GRAY || background == WHITE) attributes |= A_REVERSE;
    }
    if (setcchar(&cell, text, attributes, pair, NULL) != ERR)
        mvwadd_wch(stdscr, row, column, &cell);
}

/* Decode shared UTF-8 text without an intermediate buffer. */
void screen_write(int row, int column, const char *text, size_t length, uint8_t colors)
{
    size_t place = 0;
    int rows, columns;
    screen_size(&rows, &columns);
    if (row < 0 || row >= rows) return;
    while (place < length && column < columns) {
        size_t size;
        uint32_t letter = letter_at(text, length, place, &size);
        screen_letter(row, column++, letter, colors);
        place += size;
    }
}

/* Clip a run before drawing, including a run starting left of the screen. */
void screen_fill(int row, int column, int count, uint32_t letter, uint8_t colors)
{
    int rows, columns;
    screen_size(&rows, &columns);
    if (row < 0 || row >= rows || count <= 0) return;
    if (column < 0) {
        if (column <= -count) return;
        count += column; column = 0;
    }
    if (column >= columns) return;
    if (count > columns - column) count = columns - column;
    while (count-- > 0) screen_letter(row, column++, letter, colors);
}

/* Hide the cursor or place it at a valid terminal cell. */
void screen_cursor(int row, int column)
{
    int rows, columns;
    screen_size(&rows, &columns);
    if (!opened) return;
    if (row < 0) { curs_set(0); return; }
    if (row >= rows || column < 0 || column >= columns) return;
    move(row, column);
    curs_set(1);
}

/* Commit curses' pending changes to the terminal. */
void screen_show(void)
{
    if (opened) refresh();
}

/* Block for Unicode input, translating only the agreed special keys. */
uint32_t screen_key(void)
{
    wint_t key;
    int result;
    if (!opened) return KEY_NONE;
    for (;;) {
        result = wget_wch(stdscr, &key);
        if (result == ERR) return KEY_NONE;
        if (result == OK) {
            if (key == 27) {
                wint_t following;
                int next;
                wtimeout(stdscr, 25);
                next = wget_wch(stdscr, &following);
                wtimeout(stdscr, -1);
                if (next == OK && ((following >= 'a' && following <= 'z') ||
                                  (following >= 'A' && following <= 'Z') ||
                                  (following >= '0' && following <= '9'))) {
                    if (following >= 'A' && following <= 'Z') following += 'a' - 'A';
                    return KEY_ALT + (uint32_t)following;
                }
                if (next == OK) unget_wch(following);
                else if (next == KEY_CODE_YES) ungetch((int)following);
            }
            return key == '\n' ? 13 : (uint32_t)key;
        }
        switch (key) {
        case TERMINAL_F10: return KEY_F10;
        case TERMINAL_BACK_TAB: return KEY_SHIFT + 9;
        case TERMINAL_SHIFT_UP: return KEY_SHIFT + KEY_UP;
        case TERMINAL_SHIFT_DOWN: return KEY_SHIFT + KEY_DOWN;
        case TERMINAL_SHIFT_LEFT: return KEY_SHIFT + KEY_LEFT;
        case TERMINAL_SHIFT_RIGHT: return KEY_SHIFT + KEY_RIGHT;
        case TERMINAL_SHIFT_HOME: return KEY_SHIFT + KEY_HOME;
        case TERMINAL_SHIFT_END: return KEY_SHIFT + KEY_END;
        case TERMINAL_SHIFT_PAGE_UP: return KEY_SHIFT + KEY_PAGE_UP;
        case TERMINAL_SHIFT_PAGE_DOWN: return KEY_SHIFT + KEY_PAGE_DOWN;
        case TERMINAL_SHIFT_CONTROL_HOME: return KEY_SHIFT + KEY_CONTROL_HOME;
        case TERMINAL_SHIFT_CONTROL_END: return KEY_SHIFT + KEY_CONTROL_END;
        case TERMINAL_UP: return KEY_UP;
        case TERMINAL_DOWN: return KEY_DOWN;
        case TERMINAL_LEFT: return KEY_LEFT;
        case TERMINAL_RIGHT: return KEY_RIGHT;
        case TERMINAL_HOME: return KEY_HOME;
        case TERMINAL_END: return KEY_END;
        case TERMINAL_PAGE_UP: return KEY_PAGE_UP;
        case TERMINAL_PAGE_DOWN: return KEY_PAGE_DOWN;
        case TERMINAL_CONTROL_HOME: return KEY_CONTROL_HOME;
        case TERMINAL_CONTROL_END: return KEY_CONTROL_END;
        case TERMINAL_RESIZED: return KEY_RESIZED;
        case TERMINAL_DELETE: return KEY_DELETE;
        case KEY_ENTER: return 13;
        case KEY_BACKSPACE: return 8;
        default: break;
        }
    }
}
