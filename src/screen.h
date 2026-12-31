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
       KEY_F1, KEY_F5, KEY_F7,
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
unsigned screen_ticks(void); /* A clock with 18 ticks a second, to notice a slow PC. It stands still on Linux. */
uint32_t screen_time(void); /* The time in 18ths of a second since some moment, on every system. On DOS that is midnight. */
int screen_key_within(int tenths); /* Waits for a key for some tenths of a second. 1 if there is one for screen_key(). */
uint32_t screen_key(void); /* Waits for a key without keeping the processor busy. */
/* On Windows the user can close the window. Until this is called, every key is then Escape, so that open boxes end. Returns 1 once. */
int screen_close_wanted(void); /* Only on Windows. */
/* How many columns show the whole paper. A window that has more makes its letters larger instead. */
void screen_paper_columns(int count); /* Only on Windows. */
/* The size of the letters that the user chose with Ctrl+wheel, in percent of what suits the monitor; 0 is automatic. */
void screen_set_letter_size(int percent); /* Only on Windows, before screen_open(). */
int screen_letter_size(void);             /* Only on Windows. */
/* Only on Windows: take cell dimensions together so preview uses the monitor's real dots.
   Returns 0 with a short reason if there is no window or fewer than four text rows. */
int screen_picture_size(int *width, int *height, const char **reason);
/* Only on Windows: copy a complete indexed picture and its 0xRRGGBB palette. 0 without memory. */
int screen_picture_show(const uint8_t *dots, int width, int height, const uint32_t *colors, int count);
/* Only on Windows: remove the picture, retaining it once when preview reopens after KEY_RESIZED. */
void screen_picture_hide(void);
/* Only on Windows: the preview's 150 dots an inch at 96 dpi follows the monitor's scaling. */
int screen_picture_dpi(void);
/* The clipboard that all programs share; clipboard.c uses it. All only on Windows. */
uint16_t *screen_clipboard_room(size_t units); /* Room for a text in UTF-16, to be filled and given. NULL without memory. */
int screen_clipboard_give(int is_filled);      /* Hands that room over, or drops it if it couldn't be filled. 0 if that failed. */
int screen_clipboard_is_ours(void);            /* 1 if no other program has copied anything since the last screen_clipboard_give(). */
int screen_clipboard_has_text(void);
uint16_t *screen_clipboard_take(size_t *units); /* A copy of the text, for memory_free(); NULL if it can't be had. */
#endif
