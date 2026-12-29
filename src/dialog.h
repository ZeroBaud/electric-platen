#ifndef EP_DIALOG_H
#define EP_DIALOG_H
/* What all boxes share: how they look and what the common keys do. */
#include "mouse.h"
#include "screen.h"

/* Draws again what is behind a box. */
typedef struct {
    void (*draw)(void *context);
    void *context;
} Backdrop;

/* The bottom line of the screen, with the keys that work now. */
void hint_draw(const char *text);
/* Darkens what lies to the right of a box and below it. */
void shadow_draw(int top, int left, int height, int width);
/* A raised panel with a title bar and a shadow. Also puts the usual hint in the bottom line. */
void panel_draw(int top, int left, int height, int width, const char *title);
/* A sunken white area, with a rim in the rows above and below it. If `total` entries don't fit in its height it gets a
   scroll bar in its last column; `first` is the first visible entry. */
void well_draw(int top, int left, int height, int width, int total, int first);
/* Where the thumb of such a scroll bar stands, from 0, and its length: 0 if there is none. */
int well_thumb(int height, int total, int first, int *length);
/* A text whose shortcut letter stands behind an "&". `use` is the COLOR_ of the surface: a box, a field, a button or a
   chosen part. Returns how many columns it took. */
int label_draw(int row, int column, const char *label, int use);
int label_width(const char *label);        /* Without the "&". */
uint32_t label_letter(const char *label);  /* The shortcut in small, or 0. */
uint32_t small_letter(uint32_t key);       /* A to Z become small. */
int text_columns(const char *text);        /* The letters in a UTF-8 text. */
/* Writes at most `room` letters; a longer text loses its end, or with `keep_end` its beginning, and shows "...". */
void clipped_draw(int row, int column, const char *text, int room, int keep_end, Colors colors);

/* A row of buttons at the right of a box, with their shadows in the row below. `focus` is the chosen one, or negative:
   then brackets mark the first one, which Enter presses. */
void buttons_draw(int row, int left, int width, const char *const *labels, int count, int focus);

/* ---- The mouse in a box ---- */
/* panel_draw() forgets the parts of the last box; then each part says where it is. Buttons do so themselves. */
enum { CONTROL_BUTTON = 100 }; /* + the button's number in its row. */
void control_place(int number, int row, int column, int width);
int control_under_mouse(void); /* Its number, or -1. */
/* Waits for a key, or until a part is clicked: then it returns KEY_MOUSE and `*control` is its number. */
uint32_t control_key(int *control);

/* What a key means in every box. The rest is up to the control that has the focus. */
enum { ACTION_NONE, ACTION_NEXT, ACTION_PREVIOUS, ACTION_ACCEPT, ACTION_CANCEL, ACTION_SHORTCUT };
/* `takes_letters`: the focus is on a field or list, where only Alt makes a shortcut. `is_button`: Space presses it. */
int dialog_action(uint32_t key, int takes_letters, int is_button);

/* Asks a question with up to 3 lines; NULL ends the lines and the buttons. Returns the button's number, or -1 for Escape. */
int ask(const Backdrop *backdrop, const char *title, const char *const *lines, const char *const *buttons, int focus);
#endif
