/* Complete pictures cross to the window only after the last strip is ready. */
#include "graphic_screen.h"
#include "memory.h"
#include "page_image.h"
#include "screen.h"
#include <string.h>

static uint8_t *back_picture; /* Only the main thread builds the next picture. */
static int picture_width, picture_height; /* Keep strips at the size chosen on opening. */

/* Reserve the whole back picture before asking the preview to draw any strips. */
int graphic_open(const char *mode, const char **reason)
{
    (void)mode;
    *reason = NULL;
    memory_free(back_picture);
    back_picture = NULL;
    if (!screen_picture_size(&picture_width, &picture_height, reason)) return 0;
    back_picture = memory_resize(NULL, (size_t)picture_width * (size_t)picture_height);
    if (!back_picture) {
        *reason = "not enough memory for the picture";
        return 0;
    }
    return 1;
}
/* Drawing must retain its original width while the window resizes. */
int graphic_width(void) { return picture_width; }
/* The title and keys are excluded from this height. */
int graphic_height(void) { return picture_height; }
/* Text keeps the existing mouse targets and counting dialog. */
int graphic_covers_text(void) { return 0; }
/* Tall strips avoid playing the page list needlessly; small windows still fit. */
int graphic_step(void) { return picture_height < 128 ? picture_height : 128; }
/* Copy every strip without comparisons, publishing only the finished picture. */
int graphic_show(int row, int rows, const uint8_t *dots)
{
    uint32_t colors[PAGE_COLORS];
    int number;
    if (!back_picture || !dots || row < 0 || rows < 1 || row > picture_height - rows) return 0;
    memcpy(back_picture + (size_t)row * (size_t)picture_width, dots, (size_t)rows * (size_t)picture_width);
    if (row + rows != picture_height) return 1;
    for (number = 0; number < PAGE_COLORS; ++number) colors[number] = page_color(number);
    return screen_picture_show(back_picture, picture_width, picture_height, colors, PAGE_COLORS);
}
/* Text overlays restore themselves without sending partial pictures. */
int graphic_show_part(int row, int rows, int left, int width, const uint8_t *dots)
{
    (void)row;
    (void)rows;
    (void)left;
    (void)width;
    (void)dots;
    return 0;
}
/* Every new view is drawn completely so there is no extra moving buffer. */
int graphic_move(int from, int to, int rows, uint8_t *room, int room_rows)
{
    (void)from;
    (void)to;
    (void)rows;
    (void)room;
    (void)room_rows;
    return 0;
}
/* Every picture already carries its full palette. */
void graphic_use_colors(void) { }
/* Wiping a text dialog must uncover the picture beneath it. */
void graphic_forget(void) { }
/* The screen layer keeps the old picture only across a delivered resize. */
void graphic_close(void)
{
    memory_free(back_picture);
    back_picture = NULL;
    picture_width = 0;
    picture_height = 0;
    screen_picture_hide();
}
/* Windows always uses the monitor's native dots. */
const char *graphic_mode(int number)
{
    (void)number;
    return NULL;
}
