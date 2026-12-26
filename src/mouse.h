#ifndef EP_MOUSE_H
#define EP_MOUSE_H
/* What the mouse did, after screen_key() returned KEY_MOUSE, and the rules that everything on the screen shares. */
#include <stdint.h>

/* MOUSE_MOVE comes only while a button is held down. */
enum { MOUSE_PRESS, MOUSE_RELEASE, MOUSE_MOVE, MOUSE_WHEEL_UP, MOUSE_WHEEL_DOWN };
typedef struct {
    int kind, row, column;
    int button;          /* 1 is the usual one, 0 none. */
    int shift;           /* 1 while Shift is held. */
    int double_click;    /* 1 for the second press of two quick ones on one cell. */
} MouseEvent;
extern MouseEvent mouse; /* The last event. */

void mouse_pair_clicks(uint32_t milliseconds); /* For the screen drivers: sees whether `mouse` is a double click. */
int mouse_inside(int row, int column, int height, int width);
int mouse_pressed(void);           /* 1 if the usual button just went down. */
int mouse_wheel(void);             /* The rows the wheel asks for: -3, 3 or 0. */
/* A button works when the mouse is let go where it was pressed. `hit` is the number of what is under the mouse, or -1.
   Returns the number of the button to carry out, or -1. */
int mouse_clicked(int hit);

/* What a scroll bar was asked for. */
enum { BAR_NOTHING, BAR_BACK, BAR_ON, BAR_PAGE_BACK, BAR_PAGE_ON, BAR_DRAG };
/* A bar with an arrow at each end. `thumb` is its place in the track between them; when it is dragged, `*wanted` gets the new
   one. `*grab` starts as 0 and belongs to the bar. */
int mouse_bar(int *grab, int row, int column, int length, int is_vertical, int thumb, int thumb_length, int *wanted);
#endif
