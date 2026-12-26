/* The rules for the mouse that menus, boxes and the window share. The screen drivers fill in `mouse`. */
#include "mouse.h"

MouseEvent mouse;

void mouse_pair_clicks(uint32_t milliseconds) {
    enum { LONGEST_PAUSE = 400 };
    static MouseEvent previous;
    static uint32_t pressed_at;
    static int has_previous;
    const int is_same_cell = mouse.row == previous.row && mouse.column == previous.column;
    mouse.double_click = 0;
    if (mouse.kind == MOUSE_WHEEL_UP || mouse.kind == MOUSE_WHEEL_DOWN) has_previous = 0;
    else if (mouse.kind != MOUSE_PRESS) { if (!is_same_cell) has_previous = 0; }
    else {
        mouse.double_click = has_previous && is_same_cell && mouse.button == previous.button && milliseconds - pressed_at <= LONGEST_PAUSE;
        has_previous = !mouse.double_click;
        previous = mouse;
        pressed_at = milliseconds;
    }
}

int mouse_inside(int row, int column, int height, int width) {
    return mouse.row >= row && mouse.column >= column && mouse.row < row + height && mouse.column < column + width;
}

int mouse_pressed(void) { return mouse.kind == MOUSE_PRESS && mouse.button == 1; }

int mouse_wheel(void) { return mouse.kind == MOUSE_WHEEL_UP ? -3 : mouse.kind == MOUSE_WHEEL_DOWN ? 3 : 0; }

int mouse_clicked(int hit) {
    static int pressed = -1;
    int clicked;
    if (mouse.button != 1) return -1;
    if (mouse.kind == MOUSE_PRESS) pressed = hit;
    if (mouse.kind != MOUSE_RELEASE) return -1;
    clicked = pressed == hit ? hit : -1;
    pressed = -1;
    return clicked;
}

int mouse_bar(int *grab, int row, int column, int length, int is_vertical, int thumb, int thumb_length, int *wanted) {
    const int cell = is_vertical ? mouse.row - row : mouse.column - column;
    if (mouse.kind == MOUSE_RELEASE) { *grab = 0; return BAR_NOTHING; }
    if (mouse.button != 1 || length < 3) return BAR_NOTHING;
    if (mouse.kind == MOUSE_MOVE && *grab) { /* It counts from 1: which cell of the thumb is held. */
        const int travel = length - 2 - thumb_length;
        *wanted = cell - *grab;
        if (*wanted > travel) *wanted = travel;
        if (*wanted < 0) *wanted = 0;
        return *wanted == thumb ? BAR_NOTHING : BAR_DRAG;
    }
    if (mouse.kind != MOUSE_PRESS || !mouse_inside(row, column, is_vertical ? length : 1, is_vertical ? 1 : length)) return BAR_NOTHING;
    if (!cell) return BAR_BACK;
    if (cell == length - 1) return BAR_ON;
    if (cell > thumb && cell <= thumb + thumb_length) { *grab = cell - thumb; return BAR_NOTHING; }
    return cell <= thumb ? BAR_PAGE_BACK : BAR_PAGE_ON;
}
