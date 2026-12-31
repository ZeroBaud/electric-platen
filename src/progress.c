/* The box that shows how far a long job is. Its time comes from the pages that are done, so it suits a PC of any speed. */
#include "progress.h"
#include "dialog.h"
#include "window_parts.h"
#include <string.h>

enum { BOX_WIDTH = 48, BOX_HEIGHT = 10, BAR_WIDTH = 36, TEXT_ROOM = 48 };
enum { SECOND = 18, LOOKS_EVERY = 4 };       /* In ticks of screen_time(). */
enum { PAGE_PARTS = 100, FIRST_GUESS = 200 }; /* Steps that the first page is taken to need. */

static struct {
    const char *title;
    unsigned pages, page;
    uint32_t steps, page_steps;       /* Of this page until now, and of the one before. */
    uint32_t began, looked, drawn;    /* Times. */
    const char *why;                  /* What holds up the work, or NULL, */
    uint32_t waits_since;             /* and since when. */
    uint8_t is_shown, is_stopped, turn;
} job;

/* The time. DOS begins anew at midnight; then the job's times are moved along. */
static uint32_t time_now(void) {
    const uint32_t now = screen_time();
    if (now < job.looked) {
        const uint32_t worked = job.looked - job.began;
        job.began = now - worked; /* Differences stay right, even if this goes below 0. */
        job.looked = job.drawn = job.waits_since = now;
    }
    return now;
}

/* Adds a number and what it counts. */
static void add_count(char *text, uint32_t number, const char *unit) {
    add_digits(text, number > 9999 ? 9999u : (unsigned)number);
    strcat(text, unit);
    if (number != 1) strcat(text, "s");
}

void progress_add_time(char *text, uint32_t seconds) {
    if (seconds < 55) add_count(text, seconds < 5 ? 5 : (seconds + 4) / 5 * 5, " second");
    else if (seconds < 100 * 60ul) add_count(text, (seconds + 30) / 60, " minute");
    else add_count(text, (seconds + 1800) / 3600, " hour");
}

/* How much of the job is done, in hundredths of a page. A page is taken to need as many steps as the one before. */
static uint32_t parts_done(void) {
    const uint32_t expected = job.page_steps ? job.page_steps : FIRST_GUESS;
    uint32_t parts;
    if (!job.page) return 0;
    if (job.page > job.pages) return (uint32_t)job.pages * PAGE_PARTS;
    parts = job.steps >= expected ? PAGE_PARTS - 1 : job.steps * PAGE_PARTS / expected;
    return (job.page - 1) * (uint32_t)PAGE_PARTS + parts;
}

/* The seconds that are left, going by those that were needed until now. */
static uint32_t seconds_left(uint32_t worked, uint32_t done, uint32_t all) {
    uint32_t left = all - done;
    if (!worked) worked = 1;
    while (left > 0xFFFFFFFFul / worked) { left >>= 1; done >>= 1; } /* Only a few digits matter. */
    return done ? left * worked / done : 0;
}

/* Writes a line of the box over what stood there. */
static void draw_line(int row, int left, const char *text) {
    const Colors colors = color_for(COLOR_BOX);
    screen_fill(row, left + 3, BOX_WIDTH - 6, ' ', colors);
    screen_write(row, left + 3, text, strlen(text), colors);
}

/* Draws the box, or only what changes in it. */
static void draw_job(uint32_t now) {
    static const char *const buttons[] = {"Cancel"};
    static const char turns[] = "|/-\\";
    const uint32_t all = (uint32_t)job.pages * PAGE_PARTS, done = parts_done();
    char text[TEXT_ROOM];
    int rows, columns, top, left;
    screen_size(&rows, &columns);
    top = (rows - BOX_HEIGHT) / 2;
    left = (columns - BOX_WIDTH) / 2;
    if (!job.is_shown) {
        panel_draw(top, left, BOX_HEIGHT, BOX_WIDTH, job.title);
        buttons_draw(top + BOX_HEIGHT - 2, left, BOX_WIDTH, buttons, 1, 0);
        hint_draw("Esc  Cancel");
        screen_cursor(-1, 0);
        job.is_shown = 1;
    }
    if (job.why && now - job.waits_since >= 3 * SECOND) strcpy(text, job.why);
    else if (!job.page) strcpy(text, "One moment, please");
    else if (job.pages && job.page > job.pages) strcpy(text, "Finishing");
    else {
        strcpy(text, "Writing page ");
        add_digits(text, job.page);
        if (job.pages) { strcat(text, " of "); add_digits(text, job.pages); }
    }
    draw_line(top + 2, left, text);
    screen_letter(top + 2, left + BOX_WIDTH - 4, (uint8_t)turns[job.turn++ & 3], color_for(COLOR_BOX)); /* It turns as long as the work goes on. */
    if (all) {
        const int full = (int)(done * BAR_WIDTH / all);
        screen_fill(top + 4, left + 3, full, 0x2588, color_for(COLOR_BOX));
        screen_fill(top + 4, left + 3 + full, BAR_WIDTH - full, 0x2591, color_for(COLOR_BOX));
        text[0] = 0;
        add_digits(text, (unsigned)(done * 100 / all));
        strcat(text, "%");
        screen_fill(top + 4, left + 3 + BAR_WIDTH, 6, ' ', color_for(COLOR_BOX));
        screen_write(top + 4, left + BOX_WIDTH - 3 - (int)strlen(text), text, strlen(text), color_for(COLOR_BOX));
        if (job.page > 1 && job.page <= job.pages) { /* The first page tells too little. */
            strcpy(text, "About ");
            progress_add_time(text, seconds_left((now - job.began) / SECOND, done, all));
            strcat(text, " left");
        } else text[0] = 0;
        draw_line(top + 5, left, text);
    } else if (job.page) draw_line(top + 4, left, "The number of pages isn't known yet.");
    screen_show();
    job.drawn = now;
}

/* Looks whether the user gave up. Other keys are thrown away. */
static void read_keys(void) {
    while (!job.is_stopped && screen_key_waiting()) {
        const uint32_t key = screen_key();
        if (key == 27 || (job.is_shown && (key == 13 || key == 10 || key == ' '))) job.is_stopped = 1; /* Enter and Space press the button. */
        if (key == KEY_MOUSE && job.is_shown && mouse_pressed() && control_under_mouse() == CONTROL_BUTTON) job.is_stopped = 1;
        if (key == KEY_RESIZED) job.is_shown = 0; /* Then it is drawn as a whole. */
    }
}

void progress_begin(const char *title, unsigned pages) {
    memset(&job, 0, sizeof job);
    job.title = title;
    job.pages = pages;
    job.began = job.looked = job.drawn = screen_time();
}

int progress_page(unsigned page) {
    if (job.page) job.page_steps = job.steps;
    job.page = page;
    job.steps = 0;
    return progress_step();
}

/* Looks for keys and draws the box, if it is time for that. */
static int look(void) {
    const uint32_t now = time_now();
    if (now - job.looked < LOOKS_EVERY || job.is_stopped) return job.is_stopped;
    job.looked = now;
    read_keys();
    if (!job.is_stopped && now - job.began >= SECOND && (!job.is_shown || now - job.drawn >= SECOND)) draw_job(now);
    return job.is_stopped;
}

int progress_step(void) {
    ++job.steps;
    return look();
}

int progress_wait(const char *why) {
    if (!why) { job.why = NULL; return job.is_stopped; }
    if (!job.why) job.waits_since = time_now();
    job.why = why;
    return look();
}
