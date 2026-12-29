/* Preferences keeps its draft until OK; the nested Colors box saves independently. */
#include "preferences.h"
#include "view_settings.h"
#include "color_model.h"
#include "settings.h"
#include "properties.h"
#include <stddef.h>
#include <string.h>
/* A check box: which setting it stands for, and where it is in the box. */
typedef struct { const char *label; size_t offset; uint8_t row, column; } Check;
#define CHECK(label, member, row, column) {label, offsetof(ViewSettings,member), row, column}
static const Check checks[] = {
    {"Show &All",0,2,3}, CHECK("&Tabs",tabs,3,3), CHECK("&Paragraph Marks",paragraph_marks,4,3),
    CHECK("&Spaces",spaces,5,3), CHECK("&Hidden Text",hidden_text,3,27),
    CHECK("&Menu",menu,7,3), CHECK("&Window Borders",window_borders,8,3),
    CHECK("Message &Bar",message_bar,9,3), CHECK("Hori&zontal",horizontal_scroll,11,3),
    CHECK("&Vertical",vertical_scroll,12,3), CHECK("Show &Line Numbers",line_numbers,13,3),
    CHECK("Show splash scr&een",splash_screen,14,3), CHECK("Mo&use",mouse,15,3)
};
enum { CHECKS = sizeof checks / sizeof *checks, COLORS = CHECKS, PREVIEW = COLORS + 1, OK = PREVIEW + 1, CANCEL = OK + 1, FOCUSES = CANCEL + 1 };

/* Toggle one choice or the combined Show All choice. */
static void toggle(ViewSettings *draft, int focus) {
    uint8_t *choice = (uint8_t *)draft + checks[focus].offset;
    if (!focus) view_set_all(draft,!view_show_all(draft));
    else *choice = (uint8_t)!*choice;
}

/* Draw the fixed reference layout. */
static void draw_preferences(const Backdrop *backdrop, const ViewSettings *draft, int focus) {
    static const char *const more[] = {"C&olors...","P&review Screen..."};
    static const char *const actions[] = {"OK","Cancel"};
    int height, width, top, left, number;
    screen_size(&height,&width); top = (height - 21) / 2; left = (width - 48) / 2;
    backdrop->draw(backdrop->context);
    panel_draw(top,left,21,48,"Preferences");
    screen_write(top+1,left+2,"Non-printing characters",23,(Colors)(color_for(COLOR_BOX) | LOOK_BOLD << LOOK_SHIFT));
    screen_write(top+6,left+2,"Show",4,(Colors)(color_for(COLOR_BOX) | LOOK_BOLD << LOOK_SHIFT));
    screen_write(top+10,left+2,"Scroll Bars",11,(Colors)(color_for(COLOR_BOX) | LOOK_BOLD << LOOK_SHIFT));
    for (number = 0; number < CHECKS; ++number) {
        const Check *check = &checks[number];
        const int use = focus == number ? COLOR_BOX_CHOSEN : COLOR_BOX;
        const int chosen = number ? *((const uint8_t *)draft + check->offset) : view_show_all(draft);
        screen_write(top+check->row,left+check->column,chosen ? "[X] " : "[ ] ",4,color_for(use));
        label_draw(top+check->row,left+check->column+4,check->label,use);
        control_place(number,top+check->row,left+check->column,check->column == 27 ? 17 : 22);
    }
    buttons_draw(top+16,left,48,more,2,focus == COLORS || focus == PREVIEW ? focus - COLORS : -1);
    if (focus != COLORS && focus != PREVIEW) { /* The brackets belong to OK. */
        screen_letter(top+16,left+7,' ',color_for(COLOR_BUTTON));
        screen_letter(top+16,left+19,' ',color_for(COLOR_BUTTON));
    }
    control_place(COLORS,top+16,left+7,13);
    control_place(PREVIEW,top+16,left+22,21);
    buttons_draw(top+18,left,48,actions,2,focus-OK);
    screen_cursor(-1,0); screen_show();
}

/* Follow shared checkbox, button, Alt-letter and matching-release mouse rules. */
const char *preferences_box(const Backdrop *backdrop) {
    ViewSettings draft = view_settings;
    const char *problem = NULL;
    int focus = 0;
    for (;;) {
        int control, action, number;
        uint32_t key;
        draw_preferences(backdrop,&draft,focus);
        key = control_key(&control);
        if (key == KEY_MOUSE) {
            if (control >= CONTROL_BUTTON && control < CONTROL_BUTTON+2) control = OK + control - CONTROL_BUTTON;
            if (control < 0 || control >= FOCUSES) continue;
            focus = control; key = focus < COLORS ? ' ' : 13;
        }
        action = dialog_action(key,0,focus >= COLORS);
        if (action == ACTION_CANCEL) return problem;
        if (action == ACTION_ACCEPT) {
            if (focus == CANCEL) return problem;
            if (focus == COLORS || focus == PREVIEW) {
                const char *failed = focus == COLORS ? colors_box(backdrop) : preview_options_box(backdrop);
                if (failed) problem = failed;
                continue;
            }
            if (memcmp(&draft,&view_settings,sizeof draft)) {
                view_settings = draft;
                screen_use_mouse(view_settings.mouse);
                if (!view_save()) problem = settings_failure();
            }
            return problem;
        }
        if (action == ACTION_NEXT || key == KEY_DOWN) focus = (focus+1)%FOCUSES;
        else if (action == ACTION_PREVIOUS || key == KEY_UP) focus = (focus+FOCUSES-1)%FOCUSES;
        else if (key == KEY_LEFT || key == KEY_RIGHT) {
            if (focus < COLORS) toggle(&draft,focus);
            else focus = COLORS + (focus-COLORS+(key == KEY_LEFT ? 3 : 1))%4;
        } else if (key == ' ' && focus < COLORS) toggle(&draft,focus);
        else {
            const uint32_t letter = small_letter(key >= KEY_ALT ? key-KEY_ALT : key);
            if (letter == 'o' || letter == 'r') {
                const char *failed = letter == 'o' ? colors_box(backdrop) : preview_options_box(backdrop);
                if (failed) problem = failed;
                continue;
            }
            for (number = 0; number < CHECKS; ++number)
                if (label_letter(checks[number].label) == letter) { focus = number; toggle(&draft,focus); break; }
        }
    }
}
