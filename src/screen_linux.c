#ifndef _XOPEN_SOURCE
#define _XOPEN_SOURCE 700
#endif
#include <ncursesw/curses.h>
#include <locale.h>
#include <signal.h>
#include <string.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>
#include <stdlib.h>
#include <limits.h>
#include <wchar.h>
/* Capture curses keys before the shared interface declares its own names. */
enum { TERMINAL_UP = KEY_UP, TERMINAL_DOWN = KEY_DOWN,
       TERMINAL_LEFT = KEY_LEFT, TERMINAL_RIGHT = KEY_RIGHT,
       TERMINAL_HOME = KEY_HOME, TERMINAL_END = KEY_END,
       TERMINAL_PAGE_UP = KEY_PPAGE, TERMINAL_PAGE_DOWN = KEY_NPAGE,
       TERMINAL_RESIZED = KEY_RESIZE, TERMINAL_DELETE = KEY_DC,
       TERMINAL_F10 = KEY_F(10), TERMINAL_F1 = KEY_F(1), TERMINAL_F2 = KEY_F(2), TERMINAL_F3 = KEY_F(3), TERMINAL_F4 = KEY_F(4),
       TERMINAL_F5 = KEY_F(5), TERMINAL_F7 = KEY_F(7), TERMINAL_BACK_TAB = KEY_BTAB, TERMINAL_MOUSE = KEY_MOUSE,
       TERMINAL_SHIFT_LEFT = KEY_SLEFT, TERMINAL_SHIFT_RIGHT = KEY_SRIGHT,
       TERMINAL_SHIFT_HOME = KEY_SHOME, TERMINAL_SHIFT_END = KEY_SEND,
       TERMINAL_CONTROL_HOME = 0x600, TERMINAL_CONTROL_END,
       TERMINAL_SHIFT_UP, TERMINAL_SHIFT_DOWN, TERMINAL_SHIFT_PAGE_UP, TERMINAL_SHIFT_PAGE_DOWN,
       TERMINAL_SHIFT_CONTROL_HOME, TERMINAL_SHIFT_CONTROL_END,
       TERMINAL_CONTROL_LEFT, TERMINAL_CONTROL_RIGHT, TERMINAL_SHIFT_CONTROL_LEFT, TERMINAL_SHIFT_CONTROL_RIGHT };
#undef KEY_UP
#undef KEY_DOWN
#undef KEY_LEFT
#undef KEY_RIGHT
#undef KEY_HOME
#undef KEY_END
#undef KEY_MOUSE
#undef COLORS
#include "codepage.h"
#include "mouse.h"
#include "properties.h"
#include "screen.h"
#include "utf8.h"

enum { SHADES = 11 };
static SCREEN *terminal;
static struct termios first_modes; /* The terminal's, before curses changed them. */
static int has_first_modes, mouse_is_used;
static int opened, saved_cursor = ERR, color_count, show_wanted;
static uint8_t made_shades[SHADES][16];
/* PC color order differs from the terminal's ANSI order. */
static const short terminal_colors[16] = {
    0, 4, 2, 6, 1, 5, 3, 7, 8, 12, 10, 14, 9, 13, 11, 15
};

/* A color's number in the cube of 6 by 6 by 6 colors that terminals with 256 have from number 16 on. */
static short cube_color(const uint8_t *wanted) {
    static const uint8_t levels[] = {0x00, 0x5F, 0x87, 0xAF, 0xD7, 0xFF};
    int part, number = 0;
    if (wanted[0] == wanted[1] && wanted[1] == wanted[2] && wanted[0] >= 8 && wanted[0] < 0xFF)
        return (short)(232 + (wanted[0] - 8 + 5) / 10); /* The grays have finer steps. */
    for (part = 0; part < 3; ++part) {
        int level, nearest = 0;
        for (level = 1; level < 6; ++level)
            if (abs(levels[level] - wanted[part]) < abs(levels[nearest] - wanted[part])) nearest = level;
        number = number * 6 + nearest;
    }
    return (short)(16 + number);
}

/* The terminal's number for one of our sixteen colors. */
static short terminal_color(int number) { return show_wanted ? cube_color(wanted_colors[number]) : terminal_colors[number]; }

/* Reinstall pairs after a live color change, including cached paragraph shades. */
void screen_refresh_colors(void) {
    int background, foreground;
    if (!opened) return;
    memset(made_shades,0,sizeof made_shades);
    for (background = 0; background < color_count; ++background)
        for (foreground = 0; foreground < color_count; ++foreground)
            init_pair((short)(1+background*color_count+foreground),terminal_color(foreground),terminal_color(background));
    clearok(stdscr,TRUE);
}

/* Ends the program for a signal. A terminal that goes on reporting the mouse would be of no use to the user. */
static void leave_for_signal(int number) {
    static const char restore[] = "\033[?1003l\033[?1002l\033[?1000l\033[?1006l\033[0m\033[?25h\033[?1049l";
    const ssize_t written = write(STDOUT_FILENO, restore, sizeof restore - 1);
    (void)written;
    if (has_first_modes) tcsetattr(STDIN_FILENO, TCSANOW, &first_modes);
    _exit(128 + number);
}

/* Makes the signals that end a program clean up first. */
static void catch_signals(void) {
    static const int numbers[] = {SIGTERM, SIGHUP, SIGINT, SIGQUIT};
    struct sigaction action;
    size_t number;
    memset(&action, 0, sizeof action);
    action.sa_handler = leave_for_signal;
    sigemptyset(&action.sa_mask);
    for (number = 0; number < sizeof numbers / sizeof *numbers; ++number) sigaction(numbers[number], &action, NULL);
}

/* Asks for movement only while a button is held (xterm's mode 1002), and for the newer reports (1006) only where curses reads
   them: for tmux it expects the older kind, and would pass the newer ones on as typed text. */
void screen_use_mouse(int wanted) {
    const char *start;
    if (!opened || wanted == mouse_is_used) return;
    mouse_is_used = wanted;
    mouseinterval(0);
    mousemask(wanted ? ALL_MOUSE_EVENTS | REPORT_MOUSE_POSITION : 0, NULL);
    start = tigetstr("kmous");
    fputs(!wanted ? "\033[?1003l\033[?1002l\033[?1000l\033[?1006l" :
          start && start != (char *)-1 && !strcmp(start, "\033[<") ? "\033[?1003l\033[?1002h\033[?1006h" :
          "\033[?1003l\033[?1006l\033[?1002h", stdout);
    fflush(stdout);
}

/* Takes one report of the mouse from curses. Returns 0 if it means nothing to us. */
static int take_mouse(void) {
    static const mmask_t presses[] = {BUTTON1_PRESSED, BUTTON2_PRESSED, BUTTON3_PRESSED};
    static const mmask_t releases[] = {BUTTON1_RELEASED, BUTTON2_RELEASED, BUTTON3_RELEASED};
    static int held; /* Reports of movement needn't say which button is down. */
    struct timespec now;
    MEVENT report;
    int button;
    if (getmouse(&report) != OK) return 0;
    memset(&mouse, 0, sizeof mouse);
    mouse.row = report.y;
    mouse.column = report.x;
    mouse.shift = (report.bstate & BUTTON_SHIFT) != 0;
    if (report.bstate & REPORT_MOUSE_POSITION) {
        if (!held) return 0;
        mouse.button = held;
        mouse.kind = MOUSE_MOVE;
    } else if (report.bstate & BUTTON4_PRESSED) mouse.kind = MOUSE_WHEEL_UP;
    else if (report.bstate & BUTTON5_PRESSED) mouse.kind = MOUSE_WHEEL_DOWN;
    else {
        for (button = 0; button < 3 && !(report.bstate & (presses[button] | releases[button])); ++button) {}
        if (button == 3) return 0;
        mouse.button = button + 1;
        mouse.kind = report.bstate & presses[button] ? MOUSE_PRESS : MOUSE_RELEASE;
        held = mouse.kind == MOUSE_PRESS ? mouse.button : 0;
    }
    clock_gettime(CLOCK_MONOTONIC, &now);
    mouse_pair_clicks((uint32_t)now.tv_sec * 1000u + (uint32_t)(now.tv_nsec / 1000000));
    return 1;
}

/* Start curses, retaining the terminal settings for endwin to restore. */
int screen_open(void)
{
    int foreground, background;
    if (opened) return 1;
    setlocale(LC_CTYPE, "");
    has_first_modes = tcgetattr(STDIN_FILENO, &first_modes) == 0;
    terminal = newterm(NULL, stdout, stdin);
    if (!terminal) return 0;
    opened = 1;
    catch_signals();
    if (raw() == ERR || noecho() == ERR || keypad(stdscr, TRUE) == ERR) {
        screen_close();
        return 0;
    }
    set_escdelay(25); /* A lone Escape must not wait for curses' one-second default. */
    saved_cursor = curs_set(0);
    color_count = 0;
    colors_choose(0);
    if (has_colors() && start_color() != ERR) {
        int available = tigetnum("colors");
        show_wanted = available >= 256;
        colors_choose(show_wanted);
        if (available >= 16 && COLOR_PAIRS >= 257) color_count = 16;
        else if (available >= 8 && COLOR_PAIRS >= 65) color_count = 8;
        for (background = 0; background < color_count; ++background)
            for (foreground = 0; foreground < color_count; ++foreground)
                init_pair((short)(1 + background * color_count + foreground),
                          terminal_color(foreground), terminal_color(background));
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
    define_key("\033[1;5D", TERMINAL_CONTROL_LEFT);
    define_key("\033[1;5C", TERMINAL_CONTROL_RIGHT);
    define_key("\033[1;6D", TERMINAL_SHIFT_CONTROL_LEFT);
    define_key("\033[1;6C", TERMINAL_SHIFT_CONTROL_RIGHT);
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
    screen_use_mouse(0);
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

/* A terminal has real bold and underlined letters, so those need no color of their own. */
static attr_t real_look(Colors *colors) {
    const unsigned look = *colors >> LOOK_SHIFT;
    const Colors plain = (Colors)(*colors & 255), page = color_for(COLOR_PAGE);
    attr_t attributes = A_NORMAL;
    *colors = plain;
    if (look & LOOK_BOLD) attributes |= A_BOLD;
    if (look & LOOK_UNDERLINE) attributes |= A_UNDERLINE;
#ifdef A_ITALIC
    if (look & LOOK_ITALIC) attributes |= A_ITALIC;
#endif
    if ((plain == color_for(COLOR_BOLD) && (color_inherited & 1)) ||
        (plain == color_for(COLOR_UNDERLINE) && (color_inherited & 2))) { if (look & (LOOK_BOLD | LOOK_UNDERLINE)) *colors = page; }
    else if (look && ((plain == color_reversed(color_for(COLOR_BOLD)) && (color_inherited & 1)) ||
                     (plain == color_reversed(color_for(COLOR_UNDERLINE)) && (color_inherited & 2))))
        *colors = color_reversed(page);
    if (color_attributes) {
        if (look & (LOOK_HIDDEN | LOOK_RAISED_OR_SMALL)) attributes |= A_DIM;
        if (look & (LOOK_STRIKE | LOOK_DOUBLE_UNDERLINE)) attributes |= A_UNDERLINE;
    }
    return attributes;
}

/* Draw one cell, substituting for letters that cannot occupy a single cell. */
void screen_letter(int row, int column, uint32_t letter, Colors colors)
{
    int rows, columns, foreground, background;
    attr_t attributes = real_look(&colors);
    short pair = 0;
    wchar_t text[2];
    cchar_t cell;
    foreground = colors & 15;
    background = colors >> 4 & 15;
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
        if (background == 7 || background == 15) attributes |= A_REVERSE;
    }
    if (setcchar(&cell, text, attributes, pair, NULL) != ERR)
        mvwadd_wch(stdscr, row, column, &cell);
}

/* The pair of a color and the page's background shaded by some percent, in steps of ten. More shading stands out
   more: it goes from a little lighter than the page to the color of the text. */
static short shaded_pair(int foreground, int percent)
{
    const Colors page = color_for(COLOR_PAGE);
    const uint8_t *ink = wanted_colors[page & 15];
    const int step = percent > 100 ? SHADES - 1 : (percent + 5) / 10;
    const short pair = (short)(1 + 16 * 16 + step * 16 + foreground);
    if (!made_shades[step][foreground]) {
        uint8_t surface[3], start[3];
        int part, light = 0;
        for (part = 0; part < 3; ++part) {
            start[part] = part == 2 ? 0xAF : 0; /* The first shade that such a terminal can tell from the page. */
            surface[part] = (uint8_t)((start[part] * (10 - step) + ink[part] * step) / 10);
            light += surface[part] * (part == 1 ? 6 : part ? 1 : 3);
        }
        init_pair(pair, light > 1100 && foreground != (page >> 4 & 15) ? 16 : terminal_color(foreground), cube_color(surface));
        made_shades[step][foreground] = 1;
    }
    return pair;
}

/* Gives letters a shaded background, or puts a pattern in the spaces if there aren't enough colors. */
void screen_shade(int row, int column, int count, int percent)
{
    const int in_color = show_wanted && COLOR_PAIRS > 1 + 16 * 16 + SHADES * 16;
    int rows, columns;
    screen_size(&rows, &columns);
    if (row < 0 || row >= rows || column < 0) return;
    for (; count > 0 && column < columns; --count, ++column) {
        cchar_t cell;
        wchar_t text[CCHARW_MAX];
        attr_t attributes;
        short pair;
        if (mvwin_wch(stdscr, row, column, &cell) == ERR || getcchar(&cell, text, &attributes, &pair, NULL) == ERR) continue;
        if (in_color) {
            if (pair < 1 || pair > 16 * 16 || (pair - 1) / 16 != (color_for(COLOR_PAGE) >> 4 & 15)) continue; /* Selected. */
            pair = shaded_pair((pair - 1) % 16, percent);
        } else if (text[0] == L' ') text[0] = percent < 34 ? 0x2591 : percent < 67 ? 0x2592 : 0x2593;
        if (setcchar(&cell, text, attributes, pair, NULL) != ERR) mvwadd_wch(stdscr, row, column, &cell);
    }
}

/* Changes the colors of letters that are on the screen already. */
void screen_recolor(int row, int column, int count, Colors colors)
{
    int rows, columns;
    screen_size(&rows, &columns);
    if (row < 0 || row >= rows || column < 0) return;
    for (; count > 0 && column < columns; --count, ++column) {
        cchar_t cell;
        wchar_t text[CCHARW_MAX];
        attr_t attributes;
        short pair;
        if (mvwin_wch(stdscr, row, column, &cell) == ERR || getcchar(&cell, text, &attributes, &pair, NULL) == ERR) continue;
        screen_letter(row, column, (uint32_t)text[0], colors);
    }
}

/* Decode shared UTF-8 text without an intermediate buffer. */
void screen_write(int row, int column, const char *text, size_t length, Colors colors)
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
void screen_fill(int row, int column, int count, uint32_t letter, Colors colors)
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

int screen_key_waiting(void) { return screen_key_within(0); }

int screen_key_within(int tenths)
{
    wint_t key;
    int result;
    if (!opened) return 1;
    wtimeout(stdscr, tenths * 100);
    result = wget_wch(stdscr, &key);
    wtimeout(stdscr, -1);
    if (result == ERR) return 0;
    if (result == KEY_CODE_YES) ungetch((int)key); else unget_wch((wchar_t)key);
    return 1;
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
        case TERMINAL_MOUSE: if (take_mouse()) return KEY_MOUSE; break;
        case TERMINAL_F10: return KEY_F10;
        case TERMINAL_F1: return KEY_F1;
        case TERMINAL_F2: return KEY_F2;
        case TERMINAL_F3: return KEY_F3;
        case TERMINAL_F4: return KEY_F4;
        case TERMINAL_F5: return KEY_F5;
        case TERMINAL_F7: return KEY_F7;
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
        case TERMINAL_CONTROL_LEFT: return KEY_CONTROL_LEFT;
        case TERMINAL_CONTROL_RIGHT: return KEY_CONTROL_RIGHT;
        case TERMINAL_SHIFT_CONTROL_LEFT: return KEY_SHIFT + KEY_CONTROL_LEFT;
        case TERMINAL_SHIFT_CONTROL_RIGHT: return KEY_SHIFT + KEY_CONTROL_RIGHT;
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

void screen_bytes(int row, int column, const uint8_t *bytes, unsigned count, int code_page, Colors colors) {
    for (; count; --count, ++bytes) screen_letter(row, column++, letter_from_byte(*bytes, code_page), colors);
}

/* Not needed: here the line is drawn at once. */
int screen_insert(int behind, uint32_t letter) { (void)behind; (void)letter; return 0; }

/* Nothing is left out here. */

unsigned screen_ticks(void) { return 0; }

uint32_t screen_time(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint32_t)now.tv_sec * 18u + (uint32_t)(now.tv_nsec / 55555556);
}

/* Lets the terminal repaint moved rows through its usual update path. */
int screen_move_rows(int top, int left, int height, int width, int distance) {
    (void)top; (void)left; (void)height; (void)width; (void)distance;
    return 0;
}
