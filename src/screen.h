#ifndef EP_SCREEN_H
#define EP_SCREEN_H
/* The text screen and the keyboard. screen_dos.c and screen_linux.c each do this their own way. */
#include <stddef.h>
#include <stdint.h>

#include "colors.h"

/* Keys that aren't letters. Control letters are 1 to 26, Enter 13, Escape 27. */
enum { KEY_NONE = 0, KEY_UP = 0x110000, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_HOME, KEY_END, KEY_PAGE_UP, KEY_PAGE_DOWN,
       KEY_CONTROL_HOME, KEY_CONTROL_END,
       KEY_CONTROL_LEFT, KEY_CONTROL_RIGHT, KEY_DELETE, KEY_RESIZED, KEY_F10, KEY_F2, KEY_F3, KEY_F4,
       KEY_F1, KEY_F5,
       KEY_CONTROL_BACKSPACE, /* Ctrl+H, where that isn't Backspace: on DOS. */
       KEY_MOUSE,             /* Not a key: `mouse` in mouse.h says what happened. */
       KEY_ALT = 0x200000,    /* Added to a small letter or digit: Alt+F is KEY_ALT + 'f'. */
       KEY_SHIFT = 0x400000   /* Added to the cursor keys and to Tab (9) only. */ };

int screen_open(void);   /* 0 if there is no usable screen. */
void screen_use_mouse(int wanted); /* Takes the mouse, if there is one, or gives it back. */
void screen_refresh_colors(void); /* Applies changed resident color tables. */
void screen_close(void); /* Puts back what was there: mode, colors, cursor. */
void screen_size(int *rows, int *columns);
/* Letters outside the screen are cut off. A letter the screen hasn't got shows as '?'. */
void screen_letter(int row, int column, uint32_t letter, Colors colors);
void screen_write(int row, int column, const char *text, size_t length, Colors colors); /* UTF-8, without control letters. */
/* Bytes of a document in its code page, none of them below 32 or 127. */
void screen_bytes(int row, int column, const uint8_t *bytes, unsigned count, int code_page, Colors colors);
void screen_fill(int row, int column, int count, uint32_t letter, Colors colors);
/* Shades letters that are on the screen already: with a darker or lighter background, or else a pattern in the spaces. */
void screen_shade(int row, int column, int count, int percent);
void screen_recolor(int row, int column, int count, Colors colors); /* Leaves the letters as they are. */
void screen_cursor(int row, int column); /* A negative row hides it. */
/* Moves a rectangle by rows; returns 0 when the caller must repaint it. */
int screen_move_rows(int top, int left, int height, int width, int distance);
/* At the cursor, moves the rest of the line to the right, up to but not into a column, and puts a letter there in its neighbour's
   colors. In a full line the last one is lost. Only until the line is drawn anew, which takes a slow PC a while. Returns 0 if it
   can't, as always on Linux. */
int screen_insert(int behind, uint32_t letter);
void screen_show(void);  /* Makes everything written since the last time visible. */
int screen_key_waiting(void); /* 1 if screen_key() won't have to wait. */
int screen_is_slow(void);     /* 1 on a PC with an 8088 or 8086, for which Layout view is a lot of work. */
unsigned screen_ticks(void); /* A clock with 18 ticks a second, to notice a slow PC. It stands still on Linux. */
int screen_key_within(int tenths); /* Waits for a key for some tenths of a second. 1 if there is one for screen_key(). */
uint32_t screen_key(void); /* Waits for a key without keeping the processor busy. */
#endif
