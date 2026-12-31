/* Checks the box for long jobs with a clock and a screen of its own: when it appears, what it says, and how it is given up. */
#include "../src/progress.h"
#include "../src/dialog.h"
#include "../src/window_parts.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint32_t now, key;
static int panels, clicked;
static char lines[25][81];

uint32_t screen_time(void) { return now; }
int screen_key_waiting(void) { return key != 0; }
uint32_t screen_key(void) { const uint32_t next = key; key = 0; return next; }
void screen_size(int *rows, int *columns) { *rows = 25; *columns = 80; }
void screen_cursor(int row, int column) { (void)row; (void)column; }
void screen_show(void) {}
Colors color_for(int use) { (void)use; return 0; }
void hint_draw(const char *text) { (void)text; }
void panel_draw(int top, int left, int height, int width, const char *title) { (void)top; (void)left; (void)height; (void)width; assert(!strcmp(title, "Job")); ++panels; }
void buttons_draw(int row, int left, int width, const char *const *labels, int count, int focus) { (void)row; (void)left; (void)width; (void)labels; (void)count; (void)focus; }
int mouse_pressed(void) { return 1; }
int control_under_mouse(void) { return clicked ? CONTROL_BUTTON : -1; }
void screen_letter(int row, int column, uint32_t letter, Colors colors) { (void)colors; assert(row < 25 && column >= 0 && column < 80); lines[row][column] = (char)(letter == 0x2588 ? '#' : letter == 0x2591 ? '.' : letter); }
void screen_fill(int row, int column, int count, uint32_t letter, Colors colors) { assert(count >= 0); while (count--) screen_letter(row, column++, letter, colors); }
void screen_write(int row, int column, const char *text, size_t length, Colors colors) { while (length--) screen_letter(row, column++, (uint8_t)*text++, colors); }
void add_digits(char *text, unsigned number) { sprintf(text + strlen(text), "%u", number); }

/* 1 if a text stands somewhere on the screen. */
static int shows(const char *text) {
    int row;
    for (row = 0; row < 25; ++row) if (strstr(lines[row], text)) return 1;
    return 0;
}

/* Begins a job on an empty screen. */
static void begin(unsigned pages) {
    memset(lines, ' ', sizeof lines);
    { int row; for (row = 0; row < 25; ++row) lines[row][80] = 0; }
    panels = clicked = 0;
    key = 0;
    progress_begin("Job", pages);
}

/* Works on a page for some seconds, with ten steps a second. */
static int work(unsigned page, int seconds) {
    int step, stopped = progress_page(page);
    for (step = 0; step < seconds * 9; ++step) { now += 2; stopped = progress_step(); }
    return stopped;
}

/* Checks a time in words. */
static void check_time(uint32_t seconds, const char *wanted) {
    char text[40] = "";
    progress_add_time(text, seconds);
    if (strcmp(text, wanted)) { printf("%lu: %s\n", (unsigned long)seconds, text); assert(0); }
}

int main(void) {
    unsigned page;
    check_time(0, "5 seconds"); check_time(41, "45 seconds"); check_time(56, "1 minute"); check_time(552, "9 minutes");
    check_time(5400, "90 minutes"); check_time(6000, "2 hours"); check_time(36000, "10 hours");
    now = 1000;
    begin(24); /* A quick job shows nothing. */
    for (page = 1; page < 25; ++page) assert(!progress_page(page) && !progress_step());
    assert(!panels);
    begin(24);
    assert(!work(1, 23) && panels == 1 && shows("Writing page 1 of 24") && !shows("left"));
    assert(!work(2, 12) && shows("Writing page 2 of 24") && shows("  6%") && shows("About 9 minutes left"));
    now = 5; /* Midnight on DOS. */
    assert(!work(3, 23) && shows("Writing page 3 of 24") && shows(" minutes left") && panels == 1);
    for (page = 4; page < 25; ++page) assert(!work(page, 2));
    assert(shows(" seconds left"));
    assert(!work(25, 2) && shows("Finishing") && shows("100%"));
    begin(0);
    assert(!work(1, 3) && shows("Writing page 1 ") && shows("isn't known yet") && !shows("%"));
    key = KEY_RESIZED;
    assert(!work(2, 3) && panels == 2);
    key = 'x';
    assert(!work(3, 1));
    key = KEY_MOUSE;
    assert(!work(3, 1));
    clicked = 1;
    key = KEY_MOUSE;
    assert(work(3, 1) && progress_page(4) && progress_step());
    begin(60000); /* Large numbers must not run over. */
    for (page = 1; page < 60000; page += 9999) assert(!work(page, 30));
    key = 27;
    assert(work(59999, 1));
    puts("same");
    return 0;
}
