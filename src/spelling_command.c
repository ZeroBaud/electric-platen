/* The streaming spelling command and its box; all its DOS code shares one loaded group. */
#include "spelling_command.h"
#include "spelling.h"
#include "codepage.h"
#include "edit_parts.h"
#include "files.h"
#include "printer.h"
#include "progress.h"
#include "settings.h"
#include "store.h"
#include "utf8.h"
#include <string.h>

enum { BOX_WIDTH = 78, BOX_HEIGHT = 14, LIST_ROWS = 4, FIELD_WIDTH = 48 };
/* The field and list precede the six buttons in the Tab order. */
enum { CHANGE, CHANGE_ALL, IGNORE, IGNORE_ALL, ADD, CANCEL, BUTTONS };
static const char *const buttons[] = {"&Change", "Change &All", "&Ignore", "Ignore A&ll", "A&dd", "Ca&ncel"};
static const char *const repeated_buttons[] = {"&Delete", "Change &All", "&Ignore", "Ignore A&ll", "A&dd", "Ca&ncel"};

/* Fixed command workspace, on the heap even on DOS; no positions are kept by the spelling engine. */
typedef struct {
    Spelling *session;
    SpellingWord word;
    SpellingSuggestions suggestions;
    TextReader reader;
    Replacement edit;
    char original[SPELLING_TEXT_ROOM], field[SPELLING_TEXT_ROOM];
    char list_path[PATH_ROOM], own_path[PATH_ROOM];
    uint8_t bytes[SPELLING_TEXT_ROOM];
    uint32_t saved, start, place, until, changed;
    int top, left, focus, chosen, first, caret, marked, looking, list_failed;
    int field_first; /* The first column of the field's text that is in sight. */
    int grab;        /* What the mouse holds of the scroll bar: see mouse_bar(). */
    const char *note;
} SpellingBox;

/* A file existence check only: opening the command reports corrupt or unreadable lists in full. */
int spelling_available(void) {
    char *path = memory_resize(NULL, PATH_ROOM);
    int present;
    if (!path) return 0;
    printer_beside("words/american.lex", path, PATH_ROOM);
    present = access(path, 0) == 0;
    memory_free(path);
    return present;
}

/* A key remains queued for the box after interrupting the suggestion search. */
static int suggestion_stop(void) { return screen_key_waiting(); }

/* Recognizes the bytes that can belong to the word under the initial cursor. */
static int word_byte(int byte, int code_page) {
    uint32_t letter;
    if (byte < 0) return 0;
    letter = letter_from_byte((uint8_t)byte, code_page);
    return (letter >= 'a' && letter <= 'z') || (letter >= 'A' && letter <= 'Z') ||
        (letter >= '0' && letter <= '9') || (letter >= 0xC0 && letter <= 0xFF && letter != 0xD7 && letter != 0xF7) ||
        (letter >= 0x391 && letter <= 0x3C9) || letter == 0x131 || letter == 0xB5 || letter == 0x192 ||
        letter == 0xAA || letter == 0xBA || letter == 0x207F || letter == 0xB2 || letter == 0xB3 || letter == 0xB9 ||
        letter == '\'' || letter == 0x2019 || letter == 0xAD || byte == LETTER_SOFT_HYPHEN;
}

/* Goes back only when the cursor is actually inside a word, bounded by this text's beginning. */
static uint32_t word_beginning(SpellingBox *box, const Document *document, uint32_t place) {
    const uint32_t floor = place >= document->main_end ? document->main_end : 0;
    reader_begin(&box->reader, document, place);
    if (word_byte(text_byte(&box->reader, place), document->code_page))
        while (place > floor && word_byte(text_byte(&box->reader, place - 1), document->code_page)) --place;
    return place;
}

/* Repeated words cannot be added or changed everywhere. */
static int enabled(const SpellingBox *box, int button) {
    return box->word.fault != SPELLING_REPEATED || (button != CHANGE_ALL && button != ADD);
}

/* Draws the usual panel, field, scrolling well, button shadows and keyboard hint. */
static void draw_box(SpellingBox *box) {
    const int repeated = box->word.fault == SPELLING_REPEATED;
    const char *const *labels = repeated ? repeated_buttons : buttons;
    const char *heading = repeated ? "Twice in a row:" : box->word.fault == SPELLING_CAPITALS ? "Capitals:" : "Not in the list:";
    int number, column, caret_column, total = 0;
    size_t field_place = 0, letter_size;
    panel_draw(box->top, box->left, BOX_HEIGHT, BOX_WIDTH, "Spelling");
    label_draw(box->top + 1, box->left + 2, heading, COLOR_BOX);
    clipped_draw(box->top + 1, box->left + 19, box->original, 54, 0, color_for(COLOR_BOX));
    label_draw(box->top + 3, box->left + 2, "Change &to", COLOR_BOX);
    well_draw(box->top + 3, box->left + 19, 1, FIELD_WIDTH, 0, 0);
    for (number = 0; field_place < (size_t)box->caret; ++number) {
        letter_at(box->field, strlen(box->field), field_place, &letter_size); field_place += letter_size;
    }
    caret_column = number;
    field_place = 0;
    box->field_first = caret_column >= FIELD_WIDTH ? caret_column - FIELD_WIDTH + 1 : 0;
    for (number = 0; field_place < strlen(box->field); ++number) {
        const uint32_t letter = letter_at(box->field, strlen(box->field), field_place, &letter_size);
        if (number >= box->field_first && number < box->field_first + FIELD_WIDTH)
            screen_letter(box->top + 3, box->left + 19 + number - box->field_first, letter,
                          color_for(box->focus == 0 && box->marked ? COLOR_BOX_CHOSEN : COLOR_FIELD));
        field_place += letter_size;
    }
    control_place(0, box->top + 3, box->left + 19, FIELD_WIDTH);
    well_draw(box->top + 5, box->left + 19, LIST_ROWS, FIELD_WIDTH, box->suggestions.count, box->first);
    label_draw(box->top + 5, box->left + 2, "&Suggestions", COLOR_BOX);
    for (number = 0; number < LIST_ROWS; ++number) {
        const int entry = box->first + number;
        const Colors colors = color_for(entry == box->chosen ? COLOR_BOX_CHOSEN : COLOR_FIELD);
        screen_fill(box->top + 5 + number, box->left + 19, FIELD_WIDTH - 1, ' ', colors);
        if (box->looking && !number)
            screen_write(box->top + 5, box->left + 19, "Looking...", 10, color_for(COLOR_FIELD));
        else if (entry < box->suggestions.count)
            clipped_draw(box->top + 5 + number, box->left + 19, box->suggestions.words[entry], FIELD_WIDTH - 1, 0, colors);
        control_place(10 + number, box->top + 5 + number, box->left + 19, FIELD_WIDTH - 1); /* The last column is the scroll bar's. */
    }
    if (box->note) clipped_draw(box->top + 10, box->left + 2, box->note, BOX_WIDTH - 4, 0, color_for(COLOR_BOX));
    buttons_draw(box->top + 11, box->left, BOX_WIDTH, labels, BUTTONS, box->focus - 2);
    /* Match buttons_draw's spacing to grey the two unavailable buttons without changing their surfaces. */
    for (number = 0; number < BUTTONS; ++number) total += label_width(labels[number]) + 6;
    column = box->left + (BOX_WIDTH - total - 3 > 1 ? BOX_WIDTH - total - 3 : 1);
    for (number = 0; number < BUTTONS; ++number) {
        const int width = label_width(labels[number]) + 4;
        if (!enabled(box, number)) screen_recolor(box->top + 11, column, width, color_for(COLOR_MENU_GRAYED));
        column += width + 2;
    }
    hint_draw("Tab  Next   Alt+letter  Choose   Enter  Change   Esc  Cancel");
    screen_cursor(box->focus == 0 ? box->top + 3 : -1, box->left + 19 + caret_column - box->field_first);
    screen_show();
}

/* Draws the found selection and places the box on the other side of the screen. */
static void place_box(Window *window, SpellingBox *box) {
    redraw_all(window);
    box->top = window->text_top + window->cursor_row > window->height / 2 ? 2 : window->height - BOX_HEIGHT - 2;
    box->left = (window->width - BOX_WIDTH) / 2;
}

/* Copies the chosen suggestion into the editable field. */
static void choose_suggestion(SpellingBox *box, int chosen) {
    if (chosen < 0 || chosen >= box->suggestions.count) return;
    box->chosen = chosen;
    if (chosen < box->first) box->first = chosen;
    if (chosen >= box->first + LIST_ROWS) box->first = chosen - LIST_ROWS + 1;
    strcpy(box->field, box->suggestions.words[chosen]);
    box->caret = (int)strlen(box->field); box->marked = 1;
}

/* Edits UTF-8 by whole letters; conversion to the document's alphabet is checked on Change. */
static void field_key(SpellingBox *box, uint32_t key) {
    size_t length = strlen(box->field), size = 1;
    int end = box->caret;
    if (key == 1) { box->marked = 1; return; }
    if (key == KEY_HOME || key == KEY_END) box->caret = key == KEY_HOME ? 0 : (int)length;
    else if (key == KEY_LEFT) {
        if (box->caret) do { --box->caret; } while (box->caret && ((unsigned char)box->field[box->caret] & 0xC0) == 0x80);
    } else if (key == KEY_RIGHT) {
        if (box->caret < (int)length) { letter_at(box->field, length, (size_t)box->caret, &size); box->caret += (int)size; }
    } else if (key == 8 || key == 127 || key == KEY_DELETE) {
        if (box->marked) box->caret = 0, end = (int)length;
        else if (key == KEY_DELETE && box->caret < (int)length) {
            letter_at(box->field, length, (size_t)box->caret, &size); end += (int)size;
        } else if (key != KEY_DELETE && box->caret)
            do { --box->caret; } while (box->caret && ((unsigned char)box->field[box->caret] & 0xC0) == 0x80);
        memmove(box->field + box->caret, box->field + end, length - (size_t)end + 1);
    } else if (key >= 32 && key < 0x110000) {
        char letter[4];
        size = put_letter(letter, key);
        if (box->marked) box->caret = 0, length = 0, box->field[0] = 0;
        if (length + size < sizeof box->field) {
            memmove(box->field + box->caret + size, box->field + box->caret, length - (size_t)box->caret + 1);
            memcpy(box->field + box->caret, letter, size); box->caret += (int)size;
        }
    } else return;
    box->marked = 0;
}

/* Puts the cursor of the field where it was clicked, or behind the text. */
static void click_field(SpellingBox *box) {
    int column = box->field_first + mouse.column - box->left - 19;
    const size_t length = strlen(box->field);
    size_t place = 0, size;
    while (column-- > 0 && place < length) { letter_at(box->field, length, place, &size); place += size; }
    box->caret = (int)place;
    box->focus = box->marked = 0;
}

/* Scrolls the suggestions with the wheel or their bar. The chosen one stays. Returns 1 if they moved. */
static int scroll_list(SpellingBox *box) {
    const int count = box->suggestions.count, last = count > LIST_ROWS ? count - LIST_ROWS : 0, before = box->first;
    int length, wanted;
    const int thumb = well_thumb(LIST_ROWS, count, box->first, &length);
    if (!last) return 0;
    if (mouse_wheel()) { if (mouse_inside(box->top + 5, box->left + 19, LIST_ROWS, FIELD_WIDTH)) box->first += mouse_wheel(); }
    else switch (mouse_bar(&box->grab, box->top + 5, box->left + 19 + FIELD_WIDTH - 1, LIST_ROWS, 1, thumb, length, &wanted)) {
    case BAR_BACK: --box->first; break;
    case BAR_ON: ++box->first; break;
    case BAR_PAGE_BACK: box->first -= LIST_ROWS; break;
    case BAR_PAGE_ON: box->first += LIST_ROWS; break;
    case BAR_DRAG: box->first = wanted * last / (LIST_ROWS - 2 - length); break;
    }
    if (box->first > last) box->first = last;
    if (box->first < 0) box->first = 0;
    return box->first != before;
}

/* Waits for a key, a click on a part of the box, or until the list has scrolled: then it is KEY_NONE. */
static uint32_t box_key(SpellingBox *box, int *control) {
    uint32_t key;
    *control = -1;
    for (;;) {
        key = screen_key();
        if (key != KEY_MOUSE) return key;
        if (scroll_list(box)) return KEY_NONE;
        *control = control_under_mouse();
        if (*control >= 10 && *control < 10 + LIST_ROWS) { /* The list takes presses, as only they can be double clicks. */
            if (mouse_pressed()) return key;
        } else if ((*control = mouse_clicked(*control)) >= 0) return key;
    }
}

/* Removes blanks at both ends of what was typed, so that only words go into the text. */
static void trim_field(SpellingBox *box) {
    size_t start = 0, length = strlen(box->field);
    while (length && box->field[length - 1] == ' ') box->field[--length] = 0;
    while (box->field[start] == ' ') ++start;
    memmove(box->field, box->field + start, length - start + 1);
    if (box->caret > (int)(length - start)) box->caret = (int)(length - start);
}

/* Opens immediately, then lets any waiting key stop suggestions without consuming that key. */
static int run_box(Window *window, SpellingBox *box) {
    int result;
    box->focus = box->first = box->caret = 0; box->chosen = -1; box->marked = 1;
    box->field[0] = 0; box->note = NULL; box->suggestions.count = 0;
    box->looking = box->word.fault != SPELLING_REPEATED;
    place_box(window, box); draw_box(box);
    if (box->looking) {
        result = spelling_suggest(box->session, box->word.letters, &box->suggestions, suggestion_stop);
        if (result == WORD_UNREADABLE) { box->note = "The word list can't be read."; box->looking = 0; box->list_failed = 1; return CANCEL; }
        choose_suggestion(box, 0);
    }
    box->looking = 0;
    for (;;) {
        uint32_t key;
        int action, control, button = -1, number;
        draw_box(box);
        key = box_key(box, &control);
        if (key == KEY_NONE) continue;
        action = dialog_action(key, box->focus < 2, box->focus >= 2);
        if (key == KEY_RESIZED) { place_box(window, box); continue; }
        if (action == ACTION_CANCEL) return CANCEL;
        if (key == KEY_MOUSE) {
            if (control >= CONTROL_BUTTON) button = control - CONTROL_BUTTON;
            else if (!control) click_field(box);
            else if (control >= 10 && control < 10 + LIST_ROWS) {
                if (box->first + control - 10 >= box->suggestions.count) continue;
                box->focus = 1; choose_suggestion(box, box->first + control - 10);
                if (mouse.double_click) button = CHANGE;
            }
        } else if (action == ACTION_NEXT || action == ACTION_PREVIOUS) {
            do { box->focus = (box->focus + (action == ACTION_NEXT ? 1 : BUTTONS + 1)) % (BUTTONS + 2); }
            while (box->focus >= 2 && !enabled(box, box->focus - 2));
            box->marked = 1;
        } else if (action == ACTION_SHORTCUT) {
            const uint32_t letter = small_letter(key >= KEY_ALT ? key - KEY_ALT : key);
            if (letter == 't') box->focus = 0, box->marked = 1;
            else if (letter == 's') box->focus = 1;
            else for (number = 0; number < BUTTONS; ++number)
                if (enabled(box, number) &&
                    label_letter(box->word.fault == SPELLING_REPEATED ? repeated_buttons[number] : buttons[number]) == letter) button = number;
        } else if (action == ACTION_ACCEPT) button = box->focus >= 2 ? box->focus - 2 : CHANGE;
        else if (box->focus == 1 && (key == KEY_UP || key == KEY_DOWN || key == KEY_HOME || key == KEY_END))
            choose_suggestion(box, key == KEY_HOME ? 0 : key == KEY_END ? box->suggestions.count - 1 : box->chosen + (key == KEY_UP ? -1 : 1));
        else if (box->focus < 2) {
            if (box->focus) box->focus = 0, box->marked = 1; /* Typing in the list writes in the field. */
            field_key(box, key);
        }
        if (button < 0 || button >= BUTTONS || !enabled(box, button)) continue;
        if (button == CHANGE || button == CHANGE_ALL) trim_field(box);
        if ((button == CHANGE || button == CHANGE_ALL) && box->word.fault != SPELLING_REPEATED && !box->field[0]) {
            box->note = "Type a word in Change to first."; continue;
        }
        return button;
    }
}

/* Moves a saved boundary with a replacement, keeping an interior cursor at the same letter where possible. */
static uint32_t moved_place(uint32_t place, uint32_t from, uint32_t to, uint32_t added) {
    if (place <= from) return place;
    if (place < to) return from + (place - from < added ? place - from : added);
    return place - (to - from) + added;
}

/* Replaces once, with the first letter's look and a separate undo step, using only resident editing calls. */
static int change_word(Window *window, SpellingBox *box, const char *text) {
    Editor *editor = window->editor;
    const uint32_t old_length = editor->document.length, to = box->word.start + box->word.length;
    uint32_t from = box->word.start;
    size_t place = 0, used = 0, length = strlen(text);
    int format, result;
    if (box->word.fault == SPELLING_REPEATED) {
        reader_begin(&box->reader, &editor->document, from);
        while (from) {
            const int byte = text_byte(&box->reader, from - 1);
            const uint32_t letter = byte < 0 ? 0 : letter_from_byte((uint8_t)byte, editor->document.code_page);
            if (byte != ' ' && byte != LETTER_TAB && byte != LETTER_NEW_LINE && letter != 0xA0) break;
            --from;
        }
        length = 0;
    }
    while (place < length) {
        size_t size;
        const uint32_t letter = letter_at(text, length, place, &size);
        const int byte = byte_from_letter(letter, editor->document.code_page);
        if (byte < 0) return EDIT_WRONG_LETTER;
        box->bytes[used++] = (uint8_t)byte; place += size;
    }
    edit_cursor_moved(editor);
    if (!used) result = edit_erase(editor, &window->cursor, from, to);
    else {
        format = typed_format(editor, box->word.start, to);
        if (format < 0) return EDIT_NO_ROOM;
        begin_replacement(&editor->document, &box->edit, from, to);
        box->edit.before.place = store_add(box->bytes, used);
        if (box->edit.before.place == NO_ROOM) return EDIT_NO_ROOM;
        box->edit.before.length = box->edit.inserted = (uint32_t)used;
        box->edit.before.letters = (uint16_t)format;
        box->edit.before.source = SCRATCH;
        result = replace_with_notes(editor, &window->cursor, &box->edit, SINGLE_STEP, NULL);
    }
    if (result == EDIT_DONE) {
        box->saved = moved_place(box->saved, from, to, (uint32_t)used);
        box->start = moved_place(box->start, from, to, (uint32_t)used);
        box->until = moved_place(box->until, from, to, (uint32_t)used);
        box->place = from + (uint32_t)used;
        ++box->changed;
        follow_insertion(window, old_length);
    }
    return result;
}

/* Copies transient overlay explanations before another overlay or the caller can replace them. */
static void tell_problem(Window *window, const char *problem) {
    window->notice[0] = 0;
    append_text(window->notice, sizeof window->notice, problem);
    window->message = window->notice;
}

/* Writes the complete 32-bit replacement total into the window's persistent message buffer. */
static void tell_finished(Window *window, uint32_t changed) {
    char reversed[11];
    unsigned count = 0;
    char *end;
    const int is_one = changed == 1;
    strcpy(window->notice, "Spelling checked");
    if (changed) {
        strcat(window->notice, ": ");
        end = window->notice + strlen(window->notice);
        do { reversed[count++] = (char)('0' + changed % 10); changed /= 10; } while (changed);
        while (count) *end++ = reversed[--count];
        strcpy(end, is_one ? " word changed" : " words changed");
    }
    window->message = window->notice;
}

/* Checks only the selected range, or the cursor's word through main text and notes, with an optional second pass. */
void spelling_command(Window *window) {
    SpellingBox *box = memory_resize(NULL, sizeof *box);
    const char *problem = NULL;
    uint32_t from, to;
    int selected, wrapped = 0, stopped = 0, failed = 0;
    if (!box) { explain(window, EDIT_NO_ROOM); return; }
    memset(box, 0, sizeof *box);
    printer_beside("words/american.lex", box->list_path, sizeof box->list_path);
    if (!settings_beside("ep-words.txt", box->own_path, sizeof box->own_path)) {
        tell_problem(window, "The settings folder for ep-words.txt can't be found."); memory_free(box); return;
    }
    box->session = spelling_open(box->list_path, box->own_path, &problem);
    if (!box->session) { tell_problem(window, problem); memory_free(box); return; }
    selected = selection_range(window, &from, &to);
    box->saved = window->cursor;
    box->start = box->place = selected ? from : word_beginning(box, &window->editor->document, from);
    box->until = selected ? to : window->editor->document.length;
    edit_cursor_moved(window->editor);
    progress_begin("Spelling", 0);
    for (;;) {
        int result = spelling_next(box->session, &window->editor->document, &box->place, box->until, &box->word, progress_step);
        int button;
        if (result == SPELLING_STOPPED) { stopped = 1; break; }
        if (result < 0) {
            tell_problem(window, result == SPELLING_READ_ERROR ? "The document can't be read." : "The word list can't be read.");
            failed = 1; break;
        }
        if (result == SPELLING_END) {
            if (!selected && !wrapped && box->start) {
                static const char *const lines[] = {"Go on from the beginning?", NULL};
                static const char *const choices[] = {"&Yes", "&No", NULL};
                const Backdrop backdrop = window_backdrop(window);
                const int answer = ask(&backdrop, "Spelling", lines, choices, 0);
                if (answer < 0) { stopped = 1; break; }
                if (!answer) { box->until = box->start; box->place = 0; wrapped = 1; progress_begin("Spelling", 0); continue; }
            }
            break;
        }
        if (!spelling_word(&window->editor->document, &box->word, box->original, sizeof box->original)) {
            tell_problem(window, "The document can't be read."); failed = 1; break;
        }
        window->anchor = box->word.start; window->cursor = box->word.start + box->word.length;
        window->is_selecting = 1; window->wanted_column = -1;
        button = box->word.fault == SPELLING_REPLACE ? CHANGE : run_box(window, box);
        if (button == CANCEL) {
            if (box->list_failed) { tell_problem(window, box->note); failed = 1; } else stopped = 1;
            break;
        }
        if (button == IGNORE_ALL && !spelling_ignore(box->session, box->word.letters)) {
            explain(window, EDIT_NO_ROOM); failed = 1; break;
        }
        if (button == ADD) settings_make_folder();
        if (button == ADD && !spelling_add(box->session, box->original, &problem)) {
            tell_problem(window, problem); failed = 1; break;
        }
        if (button == CHANGE || button == CHANGE_ALL) {
            const char *text = box->word.fault == SPELLING_REPLACE ? box->word.replacement : box->field;
            result = change_word(window, box, text);
            if (result < 0) { explain(window, result); failed = 1; break; }
            if (button == CHANGE_ALL && !spelling_change_always(box->session, box->word.letters, text)) {
                explain(window, EDIT_NO_ROOM); failed = 1; break;
            }
        }
        redraw_all(window);
        progress_begin("Spelling", 0);
    }
    if (!stopped && !failed) {
        window->cursor = box->saved; window->is_selecting = 0; window->wanted_column = -1;
        tell_finished(window, box->changed);
    } else if (stopped) tell_problem(window, "Spelling stopped");
    spelling_close(box->session);
    memory_free(box);
    redraw_all(window);
}
