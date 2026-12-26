#ifndef EP_GRAPHIC_SCREEN_H
#define EP_GRAPHIC_SCREEN_H
/* A screen that can show dots: Sixel in a terminal, or VGA and VESA modes on DOS. */
#include <stddef.h>
#include <stdint.h>

/* `mode` is one of graphic_mode()'s, or empty for the best one. On failure returns 0 and sets `reason` to why, for the user. */
int graphic_open(const char *mode, const char **reason);
int graphic_width(void);
int graphic_height(void);
int graphic_covers_text(void); /* 1 if no rows of text stay visible, 0 if the first and last row of the screen do. */
int graphic_step(void);        /* The rows of a strip must be a multiple of this, except for the last one's. */
/* Shows a strip: colors by their numbers in page_image.h. 0 if that failed. */
int graphic_show(int row, int rows, const uint8_t *dots);
/* Shows only some columns of a strip, both numbers a multiple of 8. Only where graphic_covers_text() is 1. */
int graphic_show_part(int row, int rows, int left, int width, const uint8_t *dots);
/* Moves whole rows to another place on the screen, which is faster than drawing them. `room` is for this many rows of dots.
   0 if the screen can't do that. */
int graphic_move(int from, int to, int rows, uint8_t *room, int room_rows);
void graphic_use_colors(void); /* Before the first strip with more than grays. */
void graphic_forget(void);     /* The screen was cleared. */
void graphic_close(void);      /* Draw the text screen anew afterwards. */
/* The modes this computer has, from 0, such as "640x480x16"; NULL behind the last, or if there is no choice. */
const char *graphic_mode(int number);
#endif
