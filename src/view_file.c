/* Settings names are needed only while reading or saving preferences. */
#include "view_settings.h"
#include "settings.h"
#include "color_model.h"
#include <stddef.h>
#include <string.h>
/* A setting: its name in ep.ini, where it is kept, and what it is if the file doesn't say. */
typedef struct { const char *name; size_t offset; uint8_t initial; } ViewName;
#define CHOICE(name, initial) {#name, offsetof(ViewSettings, name), initial}
static const ViewName names[] = {
    CHOICE(splash_screen,1), CHOICE(mouse,1), CHOICE(layout,0), CHOICE(printed_breaks,0),
    CHOICE(ruler,0), CHOICE(ribbon,1), CHOICE(status_bar,1), CHOICE(tabs,1),
    CHOICE(paragraph_marks,0), CHOICE(spaces,0), CHOICE(menu,1), CHOICE(window_borders,1),
    CHOICE(message_bar,1), CHOICE(horizontal_scroll,1), CHOICE(vertical_scroll,1),
    CHOICE(line_numbers,1), CHOICE(hidden_text,1)
};

/* Invalid values reset to defaults, including invalid duplicate assignments. */
void view_load(void) {
    unsigned number;
    char value[32];
    for (number = 0; number < sizeof names / sizeof *names; ++number) {
        uint8_t chosen = names[number].initial;
        if (settings_read(names[number].name, value, sizeof value)) {
            if (!strcmp(value,"on") || !strcmp(value,"true") || !strcmp(value,"1")) chosen = 1;
            if (!strcmp(value,"off") || !strcmp(value,"false") || !strcmp(value,"0")) chosen = 0;
        }
        *((uint8_t *)&view_settings + names[number].offset) = chosen;
    }
    if (settings_read("show_all", value, sizeof value) &&
        (!strcmp(value,"on") || !strcmp(value,"true") || !strcmp(value,"1"))) view_set_all(&view_settings, 1);
}

/* Keep foreign lines in place, and write the C++ spellings. */
int view_save(void) {
    unsigned number;
    int fine;
    settings_hold();
    fine = settings_remove("show_all");
    for (number = 0; number < sizeof names / sizeof *names; ++number)
        if (!settings_write(names[number].name, *((uint8_t *)&view_settings + names[number].offset) ? "on" : "off")) fine = 0;
    if (!color_save()) fine = 0;
    if (!settings_release()) fine = 0;
    return fine;
}
