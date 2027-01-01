/* The C++ choice and measurement forms, using the shared dialog surfaces. */
#include "box.h"
#include "drop_list.h"
#include "utf8.h"
#include "properties.h"
#include <string.h>

/* Where the user is in a form. */
typedef struct {
    int focus;           /* The field or button that the keys go to. */
    int replace;         /* 1 if the next letter typed replaces the field's whole text. */
    int invalid;         /* The field that OK found a mistake in, or -1. */
    size_t caret;        /* In bytes of the field's text. */
    const char *problem; /* What is wrong, or NULL. */
} FormState;

/* Where the box stands, and which of its fields are in sight. */
typedef struct { int top, left, width, height, visible, first; } FormPlace;
enum { TEXT_FIELD_WIDTH = 18 };
static const char *const buttons[] = { "OK", "Cancel" };

/* Count form rows up to a field, including its heading. */
static int field_row(const BoxField *fields, int number, int choices) {
    int row = 0, field;
    for (field = 0; field <= number; ++field) {
        if (!choices && fields[field].heading) ++row;
        if (field != number) ++row;
    }
    return row;
}

/* Fit each reference form and scroll enough to show the focused control. */
static FormPlace form_place(const BoxField *fields, int count, int focus, int choices, int extra) {
    FormPlace place;
    int rows, columns, total = field_row(fields, count - 1, choices) + 1, wanted;
    screen_size(&rows, &columns);
    place.width = choices ? 64 : extra ? 66 : 58;
    if (place.width > columns - 2) place.width = columns - 2;
    place.visible = rows - (choices ? 8 : 10);
    if (place.visible > total) place.visible = total;
    if (place.visible < 1) place.visible = 1;
    place.height = place.visible + (choices ? 6 : 8);
    place.top = rows > place.height ? (rows - place.height) / 2 : 0;
    place.left = columns > place.width ? (columns - place.width) / 2 : 0;
    wanted = focus < count ? field_row(fields, focus, choices) - place.visible + 1 : total - place.visible;
    place.first = wanted > 0 ? wanted : 0;
    if (choices && place.first > total - place.visible) place.first = total - place.visible;
    return place;
}

/* Write UTF-8 text to a fixed number of cells, without adding an ellipsis. */
static void field_text(int row, int column, const char *text, int room, Colors colors) {
    size_t place = 0, size, length = strlen(text);
    while (place < length && room-- > 0) {
        uint32_t letter = letter_at(text, length, place, &size);
        screen_letter(row, column++, letter, colors);
        place += size;
    }
}

/* Draw the exact Paragraph validation sentence without shortcut markers. */
static void draw_error(int row, int column, int room, const char *label) {
    char text[96];
    char *end = text;
    const char *start = "Invalid ";
    while (*start) *end++ = *start++;
    while (*label) { if (*label != '&') *end++ = *label; ++label; }
    strcpy(end, ". Check the units and range.");
    field_text(row, column, text, room, color_for(COLOR_BOX));
}

/* Find a byte boundary before the caret. */
static size_t previous_place(const char *text, size_t place) {
    if (place) --place;
    while (place && ((unsigned char)text[place] & 0xc0) == 0x80) --place;
    return place;
}

/* How wide a field of a measurement form is. */
static int field_width(const BoxField *field) { return field->width ? field->width : TEXT_FIELD_WIDTH; }

/* Draw one field's surface and its reference label or check mark. */
static void draw_field(FormPlace place, BoxField *field, int row, int focused, int choices, const FormState *state) {
    int column = place.left + (choices ? 28 : 30), width = choices ? place.width - 31 : field_width(field);
    int use = focused && (choices || state->replace) ? COLOR_BOX_CHOSEN : COLOR_FIELD;
    Colors colors;
    if (!choices && field->kind == FIELD_CHECK) {
        use = focused ? COLOR_BOX_CHOSEN : COLOR_BOX;
        screen_write(row, place.left + 4, !strcmp(field->value, "On") ? "[X] " :
                     !strcmp(field->value, "Off") ? "[ ] " : "[-] ", 4, color_for(use));
        label_draw(row, place.left + 8, field->label, use);
        return;
    }
    colors = color_for(use);
    {
        int length = label_draw(row, place.left + (choices ? 2 : 4), field->label, COLOR_BOX);
        if (choices) screen_letter(row, place.left + 2 + length, ':', color_for(COLOR_BOX));
    }
    screen_fill(row, column, width, ' ', colors);
    {
        size_t first = 0, size, letters = 0, cursor = 0;
        while (cursor < state->caret && cursor < strlen(field->value) && focused) {
            letter_at(field->value, strlen(field->value), cursor, &size);
            cursor += size;
            ++letters;
        }
        if (!choices && focused && !state->replace && letters > (size_t)(width - 5)) {
            size_t skip = letters - (size_t)(width - 5);
            while (skip--) { letter_at(field->value, strlen(field->value), first, &size); first += size; }
        }
        field_text(row, column + 1, field->kind == FIELD_CHECK && !*field->value ? "[-]" : field->value + first, width - (choices ? 2 : 4), colors);
        if (!choices && focused && !state->replace && field->kind == FIELD_TEXT)
            screen_cursor(row, column + 1 + (letters > (size_t)(width - 5) ? width - 5 : (int)letters));
    }
    if (field->drops_list) screen_letter(row, choices ? place.left + place.width - 4 : column + width - 2,
                                      0x25bc, colors);
}

/* Draw only the box over its previous image; the caller restores any covered backdrop. */
static void draw_form(const char *title, BoxField *fields, int count, const char *note,
                      const FormState *state, FormPlace place, int choices, const char *const *labels, int button_count) {
    int field;
    panel_draw(place.top, place.left, place.height, place.width, title);
    screen_cursor(-1, 0);
    for (field = 0; field < count; ++field) {
        int row = field_row(fields, field, choices) - place.first;
        const int is_check = fields[field].kind == FIELD_CHECK;
        if (!choices && fields[field].heading && row - 1 >= 0 && row - 1 < place.visible)
            field_text(place.top + 1 + row, place.left + 2, fields[field].heading, place.width - 4,
                       (Colors)(color_for(COLOR_BOX) | LOOK_BOLD << LOOK_SHIFT));
        if (row >= 0 && row < place.visible)
            draw_field(place, &fields[field], place.top + 2 + row, state->focus == field, choices, state);
        if (row >= 0 && row < place.visible)
            control_place(field, place.top + 2 + row, place.left + (choices ? 2 : is_check ? 4 : 30),
                          choices ? place.width - 4 : is_check ? place.width - 8 : field_width(&fields[field]));
    }
    if (!choices) {
        if (state->invalid >= 0)
            draw_error(place.top + place.height - 5, place.left + 2, place.width - 4, fields[state->invalid].label);
        else if (state->problem) field_text(place.top + place.height - 5, place.left + 2, state->problem, place.width - 4, color_for(COLOR_BOX));
        else if (note) field_text(place.top + place.height - 5, place.left + 2, note, place.width - 4, color_for(COLOR_BOX));
        hint_draw(state->focus < count && fields[state->focus].kind == FIELD_CHECK ?
            "Up/Down  Field    Space  Change    Enter  OK    Esc  Cancel" :
            "Tab  Next    Down  List    Enter  OK    Esc  Cancel");
    } else if (state->focus < count)
        hint_draw(fields[state->focus].drops_list ?
            "Up/Down  Field    Space  List    Left/Right  Change    Enter  OK    Esc  Cancel" :
            "Up/Down  Field    Left/Right  Change    Enter  OK    Esc  Cancel");
    if (button_count == 2 || state->focus >= count)
        buttons_draw(place.top + place.height - 3, place.left, place.width, labels, button_count, state->focus - count);
    else {
        int number, total = 0, column;
        for (number = 0; number < button_count; ++number) total += label_width(labels[number]) + 6;
        column = place.left + (place.width - total - 3 > 1 ? place.width - total - 3 : 1);
        for (number = 0; number < button_count - 2; ++number) column += label_width(labels[number]) + 6;
        buttons_draw(place.top + place.height - 3, place.left, place.width, labels, button_count, button_count);
        screen_letter(place.top + place.height - 3, column, '[', color_for(COLOR_BUTTON));
        screen_letter(place.top + place.height - 3, column + 5, ']', color_for(COLOR_BUTTON));
    }
    screen_show();
}

/* Select a complete value on a focus move. */
static void focus_on(FormState *state, int focus) {
    state->focus = focus;
    state->caret = 0;
    state->replace = 1;
    state->invalid = -1;
    state->problem = NULL;
}

/* Leaves a mixed setting as the text has it, and with it those of its group that were mixed too. */
static void restore_mixed(BoxField *fields, int count, int number) {
    int other;
    for (other = 0; other < count; ++other) {
        if (other != number && (!fields[number].exclusive_group || fields[other].exclusive_group != fields[number].exclusive_group)) continue;
        if (!fields[other].was_mixed) continue;
        *fields[other].value = 0;
        fields[other].changed = 0;
    }
}

/* Toggle a check or advance a choice, preserving changed-only application. */
static void step_field(BoxField *fields, int count, int number, int direction) {
    BoxField *field = &fields[number];
    int total = 0, selected = -1, other;
    if (field->step) field->step(field->value, direction);
    else if (field->kind == FIELD_CHECK) {
        /* Of mixed text a check box goes from mixed to On, Off and back; then nothing changes after all. */
        const char *last = direction > 0 ? "Off" : "On";
        if (field->was_mixed && !strcmp(field->value, last)) { restore_mixed(fields, count, number); return; }
        strcpy(field->value, !*field->value ? (direction > 0 ? "On" : "Off") : !strcmp(field->value, "On") ? "Off" : "On");
    }
    else if (field->choices) {
        while (field->choices[total]) {
            if (!strcmp(field->value, field->choices[total])) selected = total;
            ++total;
        }
        if (!total) return;
        selected = selected < 0 ? (direction > 0 ? 0 : total - 1) : (selected + direction + total) % total;
        strcpy(field->value, field->choices[selected]);
    } else return;
    field->changed = 1;
    if (field->exclusive_group && !strcmp(field->value, "On"))
        for (other = 0; other < count; ++other)
            if (other != number && fields[other].exclusive_group == field->exclusive_group) {
                strcpy(fields[other].value, "Off");
                fields[other].changed = 1;
            }
}

/* Edit a small UTF-8 measurement with selection, arrows and deletion. */
static void edit_field(BoxField *field, FormState *state, uint32_t key) {
    size_t length = strlen(field->value), end, size = 0;
    char added[4];
    if (state->caret > length) state->caret = length;
    if (key == 1) { state->replace = 1; return; }
    if (key == KEY_HOME) { state->caret = 0; state->replace = 0; return; }
    if (key == KEY_END) { state->caret = length; state->replace = 0; return; }
    if (key == KEY_LEFT) { state->caret = previous_place(field->value, state->caret); state->replace = 0; return; }
    if (key == KEY_RIGHT) {
        if (state->replace) state->caret = length;
        else if (state->caret < length) { letter_at(field->value, length, state->caret, &size); state->caret += size; }
        state->replace = 0; return;
    }
    if (key != 8 && key != 127 && key != KEY_DELETE && !(key >= 32 && key <= 0x10ffff)) return;
    if (state->replace) { *field->value = 0; length = state->caret = 0; state->replace = 0; }
    end = state->caret;
    if (key == 8 || key == 127) state->caret = previous_place(field->value, state->caret);
    else if (key == KEY_DELETE) {
        if (end < length) { letter_at(field->value, length, end, &size); end += size; }
    } else size = put_letter(added, key);
    if (key == 8 || key == 127 || key == KEY_DELETE) size = 0;
    {
        size_t place = 0, characters = 0, step;
        while (place < length) { letter_at(field->value, length, place, &step); place += step; ++characters; }
        if (size && characters >= (size_t)(field->text_limit ? field->text_limit : 24)) return;
    }
    if (length - (end - state->caret) + size >= sizeof field->value) return;
    memmove(field->value + state->caret + size, field->value + end, length - end + 1);
    if (size) memcpy(field->value + state->caret, added, size);
    state->caret += size;
    field->changed = 1;
    state->invalid = -1;
}

/* Puts the caret of the focused text under the mouse, which is on a field that starts at `column`. */
static void caret_to_mouse(const BoxField *field, FormState *state, int column) {
    const int room = field_width(field) - 5;
    const size_t length = strlen(field->value);
    size_t place = 0, size;
    int letters = 0, wanted = mouse.column - column - 1;
    if (wanted < 0) wanted = 0;
    for (; place < state->caret && place < length; place += size, ++letters) letter_at(field->value, length, place, &size);
    if (letters > room) wanted += letters - room; /* That many are out of sight at the left. */
    for (place = 0; place < length && wanted; place += size, --wanted) letter_at(field->value, length, place, &size);
    state->caret = place;
    state->replace = 0;
}

/* Turns a click on a part of the form into the key that does the same. KEY_NONE if there is nothing more to do. */
static uint32_t form_click(const BoxField *fields, int count, FormState *state, FormPlace place, int choices, int control) {
    const int focus = control >= CONTROL_BUTTON ? count + control - CONTROL_BUTTON : control, old_focus = state->focus;
    if (focus != old_focus) focus_on(state, focus);
    if (focus >= count) return 13;
    if (choices || fields[focus].kind == FIELD_CHECK) return ' ';
    if (fields[focus].kind != FIELD_TEXT || mouse.column >= place.left + 30 + field_width(&fields[focus]) - 3) return KEY_DOWN; /* The list. */
    if (focus == old_focus) caret_to_mouse(&fields[focus], state, place.left + 30);
    return KEY_NONE;
}

/* Validate changed nonblank values and select the first invalid field. */
static int validate_fields(BoxField *fields, int count, FormState *state) {
    int field;
    for (field = 0; field < count; ++field)
        if (fields[field].changed && *fields[field].value && fields[field].allowed &&
            !fields[field].allowed(field, fields[field].value)) {
            focus_on(state, field);
            state->invalid = field;
            return 0;
        }
    return 1;
}

/* Run a drop list and restore the backdrop once when it closes. */
static void choose_field(const Backdrop *backdrop, BoxField *fields, FormState *state, FormPlace place, int choices) {
    BoxField *field = &fields[state->focus];
    int selected = 0, number, result;
    if (!field->choices) return;
    if (field->step && *field->value) {
        int wanted, offered;
        if (measurement_read(field->value, "pt", &wanted))
            for (number = 0; field->choices[number]; ++number) {
                selected = number;
                if (measurement_read(field->choices[number], "pt", &offered) && offered >= wanted) break;
            }
    }
    for (number = 0; field->choices[number]; ++number)
        if (!strcmp(field->value, field->choices[number])) selected = number;
    result = drop_list(place.top + 2 + field_row(fields, state->focus, choices) - place.first,
                       place.left + (choices ? 28 : 30), choices ? place.width - 31 : field_width(field),
                       field->choices, selected, field->value, state->focus,
                       choices || field->kind == FIELD_TEXT ? field->allowed : NULL);
    backdrop->draw(backdrop->context);
    if (result == 1) {
        if (field->step) field->step(field->value, 0);
        field->changed = 1;
        state->replace = 1;
        state->invalid = -1;
    }
}

/* Interpret the focused control's keys using its reference form's rules. */
static void field_key(const Backdrop *backdrop, BoxField *fields, int count, FormState *state,
                        FormPlace place, uint32_t key, int choices) {
    int number;
    if (state->focus >= count) {
        if (choices && (key == KEY_LEFT || key == KEY_RIGHT)) focus_on(state, state->focus == count ? count + 1 : count);
        return;
    }
    if (key >= KEY_ALT && key < KEY_ALT + 128) return;
    if (choices) {
        if (key == ' ' && fields[state->focus].drops_list) choose_field(backdrop, fields, state, place, 1);
        else if (key == ' ' || key == KEY_LEFT || key == KEY_RIGHT)
            step_field(fields, count, state->focus, key == KEY_LEFT ? -1 : 1);
    } else if (fields[state->focus].kind == FIELD_CHECK) {
        if (key == ' ') step_field(fields, count, state->focus, 1);
    } else if (key == KEY_DOWN || (key == ' ' && (fields[state->focus].kind != FIELD_TEXT || state->replace)))
        choose_field(backdrop, fields, state, place, 0);
    else if (fields[state->focus].kind == FIELD_TEXT) edit_field(&fields[state->focus], state, key);
    else if (((key >= 'A' && key <= 'z') || (key >= '0' && key <= '9')) && fields[state->focus].choices) {
        BoxField *field = &fields[state->focus];
        int current = -1;
        for (number = 0; field->choices[number]; ++number) if (!strcmp(field->value, field->choices[number])) current = number;
        current = drop_initial(field->choices, current, key);
        if (current >= 0) { strcpy(field->value, field->choices[current]); field->changed = 1; }
    }
}

/* Validate first, then let the caller keep an unsuccessful application open. */
static int accept_form(BoxField *fields, int count, FormState *state, const BoxExtras *extras) {
    if (!validate_fields(fields, count, state)) return 0;
    state->problem = extras && extras->accept ? extras->accept(extras->context, fields) : NULL;
    return !state->problem || !*state->problem;
}

/* Share focus, validation and backdrop policy while keeping the two reference key maps. */
static int run_form(const Backdrop *backdrop, const char *title, BoxField *fields, int count,
                    const char *note, int choices, const BoxExtras *extras) {
    const int all = count;
    int height = 0;
    FormState state = { 0, 1, -1, 0, NULL };
    const char *labels[5];
    int number, extra = extras ? extras->count : 0, button_count = extra + 2;
    if (count < 1 || count > 11 || extra < 0 || extra > 3) return 0;
    for (number = 0; number < extra; ++number) labels[number] = extras->buttons[number];
    labels[extra] = buttons[0];
    labels[extra + 1] = buttons[1];
    for (number = 0; number < count; ++number) {
        fields[number].changed = 0;
        fields[number].was_mixed = !*fields[number].value;
    }
    backdrop->draw(backdrop->context);
    for (;;) {
        FormPlace place = form_place(fields, count = all - (extras ? extras->hidden : 0), state.focus, choices, extra);
        uint32_t key;
        int action, old_focus, control;
        /* In a measurement form the arrows leave a check box, but open the list of a field. */
        const int is_check = state.focus < count && fields[state.focus].kind == FIELD_CHECK, moves_by_arrows = choices || is_check;
        char previous[sizeof fields[0].value];
        if (height && height != place.height) backdrop->draw(backdrop->context); /* Some fields came or went. */
        height = place.height;
        draw_form(title, fields, count, note, &state, place, choices, labels, button_count);
        key = control_key(&control);
        if (key == KEY_MOUSE) key = form_click(fields, count, &state, place, choices, control);
        if (key == KEY_NONE) continue;
        action = dialog_action(key, !choices && !is_check && state.focus < count, state.focus >= count);
        if (key == KEY_RESIZED) { backdrop->draw(backdrop->context); continue; }
        if (action == ACTION_CANCEL) return 0;
        if (action == ACTION_ACCEPT) {
            if (state.focus == count + extra + 1) return 0;
            if (state.focus >= count && state.focus < count + extra) {
                state.invalid = -1;
                state.problem = extras->button(extras->context, fields, state.focus - count);
            } else if (accept_form(fields, count, &state, extras)) return 1;
            continue;
        }
        if (action == ACTION_NEXT || action == ACTION_PREVIOUS || (moves_by_arrows && (key == KEY_UP || key == KEY_DOWN))) {
            int backward = action == ACTION_PREVIOUS || key == KEY_UP;
            focus_on(&state, (state.focus + (backward ? count + button_count - 1 : 1)) % (count + button_count));
            continue;
        }
        if (action == ACTION_SHORTCUT) {
            uint32_t letter = small_letter(key >= KEY_ALT ? key - KEY_ALT : key);
            /* On a check box a plain letter only finds a field: it must not close the box by mistake. */
            const int may_close = !choices && (!is_check || key >= KEY_ALT);
            if (may_close && letter == 'c') return 0;
            if (may_close && letter == 'o') {
                if (accept_form(fields, count, &state, extras)) return 1;
                continue;
            }
            for (number = 0; number < extra; ++number)
                if (label_letter(labels[number]) == letter) {
                    state.invalid = -1;
                    state.problem = extras->button(extras->context, fields, number);
                    break;
                }
            if (number < extra) continue;
            for (number = 0; number < count; ++number)
                if (label_letter(fields[number].label) == letter) {
                    focus_on(&state, number);
                    if (fields[number].kind == FIELD_CHECK) {
                        step_field(fields, count, number, 1);
                        if (extras && extras->changed) extras->changed(extras->context, fields, number);
                    }
                    break;
                }
            continue;
        }
        old_focus = state.focus;
        if (old_focus < count) strcpy(previous, fields[old_focus].value);
        field_key(backdrop, fields, count, &state, place, key, choices);
        if (old_focus < count && strcmp(previous, fields[old_focus].value)) {
            state.problem = NULL;
            if (extras && extras->changed) extras->changed(extras->context, fields, old_focus);
        } else if (old_focus < count && fields[old_focus].kind == FIELD_TEXT &&
                   (key == 8 || key == 127 || key == KEY_DELETE || (key >= 32 && key <= 0x10ffff)))
            state.problem = NULL;
    }
}

/* Show the measurement form with caller-owned staging hooks. */
int box_form(const Backdrop *backdrop, const char *title, BoxField *fields, int count,
             const char *note, const BoxExtras *extras) {
    return run_form(backdrop, title, fields, count, note, 0, extras);
}

/* Show the reusable Paragraph form. */
int box_fields(const Backdrop *backdrop, const char *title, BoxField *fields, int count, const char *note) {
    return run_form(backdrop, title, fields, count, note, 0, NULL);
}

/* Show the reusable Character choice rows. */
int box_choices(const Backdrop *backdrop, const char *title, BoxField *fields, int count) {
    return run_form(backdrop, title, fields, count, NULL, 1, NULL);
}
