#ifndef EP_SCREEN_H
#define EP_SCREEN_H
/* The text screen and the keyboard. screen_dos.c and screen_linux.c each do this their own way. */
#include <stddef.h>
#include <stdint.h>

/* A color byte as on a PC text screen: letter color in the low four bits, background in the high four. */
#define COLORS(letter, background) ((uint8_t)((letter) | (background) << 4))
enum { BLACK, BLUE, GREEN, CYAN, RED, MAGENTA, BROWN, LIGHT_GRAY, DARK_GRAY, LIGHT_BLUE, LIGHT_GREEN, LIGHT_CYAN, LIGHT_RED, PINK, YELLOW, WHITE };

/* Keys that aren't letters. Control letters are 1 to 26, Enter 13, Escape 27. */
enum { KEY_NONE = 0, KEY_UP = 0x110000, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_HOME, KEY_END, KEY_PAGE_UP, KEY_PAGE_DOWN,
       KEY_CONTROL_HOME, KEY_CONTROL_END, KEY_DELETE, KEY_RESIZED, KEY_F10,
       KEY_ALT = 0x200000,    /* Added to a small letter or digit: Alt+F is KEY_ALT + 'f'. */
       KEY_SHIFT = 0x400000   /* Added to the cursor keys and to Tab (9) only. */ };

int screen_open(void);   /* 0 if there is no usable screen. */
void screen_close(void); /* Puts back what was there: mode, colors, cursor. */
void screen_size(int *rows, int *columns);
/* Letters outside the screen are cut off. A letter the screen hasn't got shows as '?'. */
void screen_letter(int row, int column, uint32_t letter, uint8_t colors);
void screen_write(int row, int column, const char *text, size_t length, uint8_t colors); /* UTF-8, without control letters. */
void screen_fill(int row, int column, int count, uint32_t letter, uint8_t colors);
void screen_cursor(int row, int column); /* A negative row hides it. */
void screen_show(void);  /* Makes everything written since the last time visible. */
uint32_t screen_key(void); /* Waits for a key without keeping the processor busy. */
/* A frame of single lines around an empty area. Every screen file shares this one, in box.c. */
void frame_draw(int top, int left, int height, int width, uint8_t colors);
#endif
