/* Sixel output and tmux passthrough converted from ui/graphic_screen.cpp. */
#include "graphic_screen.h"
#include "memory.h"
#include "page_image.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <unistd.h>

static int screen_width, screen_height, cell_height, pane_left, pane_top, passes, output_failed;
static uint8_t color_sent[PAGE_COLORS];
static uint8_t *shown; /* What is on the screen, or NULL. */

/* Send a byte, doubling escapes inside tmux's passthrough envelope. */
static void send_byte(int byte) {
    if (passes && byte == 27 && putchar(byte) == EOF) output_failed = 1;
    if (putchar(byte) == EOF) output_failed = 1;
}
/* Send a fixed escape sequence or text. */
static void send_text(const char *text) { while (*text) send_byte((unsigned char)*text++); }
/* Write an unsigned decimal value without formatted output. */
static void send_number(unsigned number) {
    char digits[12];
    unsigned count = 0;
    do { digits[count++] = (char)('0' + number % 10); number /= 10; } while (number);
    while (count) send_byte(digits[--count]);
}
/* Wait briefly for a terminal response. */
static int input_ready(void) {
    fd_set input;
    struct timeval timeout = {1, 500000};
    FD_ZERO(&input); FD_SET(STDIN_FILENO, &input);
    return select(STDIN_FILENO + 1, &input, NULL, NULL, &timeout) > 0;
}
/* Parse a bounded sequence of terminal response numbers. */
static unsigned numbers_after(const char *answer, const char *mark, int *values, unsigned room) {
    const char *cursor = strstr(answer, mark);
    unsigned count = 0;
    if (!cursor) return 0;
    cursor += strlen(mark);
    while (*cursor && count < room) {
        unsigned value = 0;
        if (*cursor < '0' || *cursor > '9') break;
        while (*cursor >= '0' && *cursor <= '9') {
            value = value * 10 + (unsigned)(*cursor++ - '0');
            if (value > 100000) return 0;
        }
        values[count++] = (int)value;
        if (*cursor++ != ';') break;
    }
    return count;
}
/* Detect the fixed size that Windows ssh reports even when the window changes. */
static int made_up(int columns, int rows, int width, int height) {
    return columns > 0 && rows > 0 && 640 / columns == width && 480 / rows == height;
}
/* Read tmux's view of the enclosing terminal without changing its settings. */
static int tmux_size(int *width, int *height, const char **reason) {
    FILE *answer = popen("tmux display-message -p -t \"$TMUX_PANE\" '#{pane_left} #{pane_top} #{client_width} #{client_height} "
        "#{client_cell_width} #{client_cell_height} #{status} #{status-position} #{allow-passthrough} #{client_termfeatures}' 2>/dev/null", "r");
    char buffer[512], *cursor, *fields[10];
    int values[6], field;
    if (!answer) return 1;
    cursor = fgets(buffer, sizeof buffer, answer); pclose(answer);
    if (!cursor) return 1;
    for (field = 0; field < 10; ++field) {
        while (*cursor == ' ') ++cursor;
        if (!*cursor) return 1;
        fields[field] = cursor;
        while (*cursor && *cursor != ' ' && *cursor != '\n') ++cursor;
        if (*cursor) *cursor++ = 0;
    }
    for (field = 0; field < 6; ++field) {
        long value = strtol(fields[field], NULL, 10);
        if (value < 0 || value > 10000) return 1;
        values[field] = (int)value;
    }
    if (!strstr(fields[9], "sixel")) { *reason = "the terminal around tmux can't show pictures (Sixel)"; return 0; }
    if (!made_up(values[2], values[3], values[4], values[5])) return 1;
    if (strcmp(fields[8], "on") && strcmp(fields[8], "all")) {
        *reason = "for real pages, type: tmux set -g allow-passthrough on"; return 0;
    }
    passes = 1; pane_left = values[0]; pane_top = values[1];
    if (!strcmp(fields[7], "top") && strcmp(fields[6], "off")) {
        int status = atoi(fields[6]); pane_top += status > 0 ? status : 1;
    }
    *width = 10; *height = 20; return 1;
}
/* Ask for Sixel capability and character dimensions before enabling graphics. */
int graphic_open(const char *mode, const char **reason) {
    char answer[256];
    unsigned length = 0, count, place;
    int values[32], sixel = 0, cell_width = 0;
    struct winsize window;
    (void)mode;
    *reason = NULL; passes = pane_left = pane_top = output_failed = 0; cell_height = 0;
    send_text("\033[16t\033[c"); fflush(stdout);
    while (length < sizeof answer - 1 && input_ready()) {
        char byte;
        if (read(STDIN_FILENO, &byte, 1) != 1) break;
        answer[length++] = byte;
        if (byte == 'c') break;
    }
    answer[length] = 0;
    count = numbers_after(answer, "\033[?", values, 32);
    for (place = 1; place < count; ++place) if (values[place] == 4) sixel = 1;
    if (!sixel) { *reason = "this terminal can't show pictures (Sixel)"; return 0; }
    memset(&window, 0, sizeof window); ioctl(STDOUT_FILENO, TIOCGWINSZ, &window);
    count = numbers_after(answer, "\033[6;", values, 32);
    if (count >= 2) { cell_height = values[0]; cell_width = values[1]; }
    else if (window.ws_col && window.ws_row) {
        cell_width = window.ws_xpixel / window.ws_col; cell_height = window.ws_ypixel / window.ws_row;
        if (made_up(window.ws_col, window.ws_row, cell_width, cell_height)) cell_width = cell_height = 0;
    }
    if (getenv("TMUX") && !tmux_size(&cell_width, &cell_height, reason)) return 0;
    if (cell_width < 4 || cell_width > 200 || cell_height < 6 || cell_height > 200) { cell_width = 10; cell_height = 20; }
    screen_width = (window.ws_col ? window.ws_col : 80) * cell_width;
    screen_height = ((window.ws_row > 2 ? window.ws_row - 2 : 23) * cell_height / 6) * 6;
    return 1;
}
/* Return the drawable width in dots. */
int graphic_width(void) { return screen_width; }
/* Return the drawable height between the text rows. */
int graphic_height(void) { return screen_height; }
/* Sixel leaves the title and keys as text. */
int graphic_covers_text(void) { return 0; }
/* Writes a dot pattern of six rows as often as it comes: "!", how often and the pattern are shorter for more than three. */
static void send_repeated(int pattern, unsigned times) {
    if (times > 3) { send_byte('!'); send_number(times); times = 1; }
    while (times--) send_byte(pattern + 63);
}

/* Writes the dots of one color in a band of six rows. */
static void send_color(const uint8_t *dots, int rows, int color) {
    const uint32_t rgb = page_color(color);
    int shift, column, line, before = 0;
    unsigned times = 0;
    send_byte('#');
    send_number((unsigned)color);
    if (!color_sent[color]) { /* What it looks like, as parts of a hundred. */
        send_text(";2");
        for (shift = 16; shift >= 0; shift -= 8) { send_byte(';'); send_number((unsigned)(((rgb >> shift & 255) * 100 + 127) / 255)); }
        send_byte('#');
        send_number((unsigned)color);
        color_sent[color] = 1;
    }
    for (column = 0; column < screen_width; ++column) {
        int pattern = 0;
        for (line = 0; line < rows; ++line) if (dots[(size_t)line * (size_t)screen_width + (size_t)column] == color) pattern |= 1 << line;
        if (pattern != before) { send_repeated(before, times); times = 0; before = pattern; }
        ++times;
    }
    if (before) send_repeated(before, times);
    send_byte('$');
}

/* Strips must begin both on a row of text and on a band of Sixel. */
int graphic_step(void) {
    int rows = cell_height;
    while (rows % 6) rows += cell_height;
    return rows;
}

/* Forgets what is on the screen: the next picture is sent as a whole. */
void graphic_forget(void) { memory_free(shown); shown = NULL; }

/* Sends a strip to the terminal, unless it is there already: a picture is slow through a network. */
int graphic_show(int row, int rows, const uint8_t *dots) {
    const size_t bytes = (size_t)screen_width * (size_t)rows, place = (size_t)row * (size_t)screen_width;
    int band, color;
    size_t dot;
    if (row < 0 || rows < 1 || row + rows > screen_height) return 0;
    if (shown && !memcmp(shown + place, dots, bytes)) return !output_failed;
    if (!shown && (shown = memory_resize(NULL, (size_t)screen_width * (size_t)screen_height)) != NULL)
        memset(shown, 255, (size_t)screen_width * (size_t)screen_height);
    if (shown) memcpy(shown + place, dots, bytes);
    if (passes) fputs("\033Ptmux;", stdout); /* tmux then hands it to the terminal as it is. */
    send_text("\0337\033[");
    send_number((unsigned)(2 + row / cell_height + pane_top));
    send_byte(';');
    send_number((unsigned)(1 + pane_left));
    send_text("H\033P0;1q\"1;1;");
    send_number((unsigned)screen_width);
    send_byte(';');
    send_number((unsigned)rows);
    memset(color_sent, 0, sizeof color_sent);
    for (band = 0; band < rows; band += 6) {
        const uint8_t *start = dots + (size_t)band * (size_t)screen_width;
        const int height = rows - band < 6 ? rows - band : 6;
        uint8_t used[PAGE_COLORS];
        memset(used, 0, sizeof used);
        for (dot = 0; dot < (size_t)height * (size_t)screen_width; ++dot) used[start[dot]] = 1;
        for (color = 0; color < PAGE_COLORS; ++color) if (used[color]) send_color(start, height, color);
        send_byte('-');
    }
    send_text("\033\\\0338");
    if (passes) fputs("\033\\", stdout);
    if (fflush(stdout) == EOF) output_failed = 1;
    return !output_failed;
}

int graphic_show_part(int row, int rows, int left, int width, const uint8_t *dots) {
    (void)row; (void)rows; (void)left; (void)width; (void)dots;
    return 0; /* Boxes are text here. */
}

int graphic_move(int from, int to, int rows, uint8_t *room, int room_rows) {
    (void)from; (void)to; (void)rows; (void)room; (void)room_rows;
    return 0;
}

/* The caller draws its text screen anew, which also removes the pictures. */
void graphic_close(void) { graphic_forget(); passes = 0; }

const char *graphic_mode(int number) { (void)number; return NULL; }
void graphic_use_colors(void) {}
