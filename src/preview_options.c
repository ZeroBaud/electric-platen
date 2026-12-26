/* Preferences > Preview Screen: how large and how fine Print Preview's pages are, and so how quickly they appear. */
#include "preferences.h"
#include "box.h"
#include "graphic_screen.h"
#include "preview.h"
#include "settings.h"
#include <string.h>

enum { MOST_MODES = 6, LABEL_ROOM = 24 };
static const char automatic[] = "Automatic";
static const char *const qualities[] = {"Quick", "Fine", NULL};

int preview_is_quick(void) {
    char value[8];
    if (settings_read("preview_quality", value, sizeof value)) return !strcmp(value, "quick");
#ifdef __WATCOMC__
    return 1;
#else
    return 0;
#endif
}

/* "640x480x16" as the user sees it: "640x480, 16 colors". */
static void mode_label(const char *mode, char *label) {
    const char *colors = strrchr(mode, 'x');
    const size_t length = (size_t)(colors - mode);
    memcpy(label, mode, length);
    strcpy(label + length, ", ");
    strcat(label, colors + 1);
    strcat(label, " colors");
}

/* Prepares the two rows of the box. Returns how many are used: without a choice of screens only the quality. */
static int prepare_fields(BoxField *fields, const char *const *choices, int modes, const char *chosen) {
    memset(fields, 0, 2 * sizeof *fields);
    fields[0].label = "Preview &screen";
    fields[0].kind = FIELD_CHOICE;
    fields[0].choices = choices;
    strcpy(fields[0].value, chosen);
    if (modes) ++fields;
    fields->label = "&Quality";
    fields->kind = FIELD_CHOICE;
    fields->choices = qualities;
    strcpy(fields->value, preview_is_quick() ? "Quick" : "Fine");
    return modes ? 2 : 1;
}

/* Keeps a new screen if the user could read it. Returns 0 if not. */
static int use_mode(const char *mode, const char *before) {
    if (!strcmp(mode, before)) return 1;
    if (*mode && !graphic_try(mode)) return 0;
    settings_write("preview_screen", mode);
    return 1;
}

const char *preview_options_box(const Backdrop *backdrop) {
    char before[LABEL_ROOM] = "", labels[MOST_MODES][LABEL_ROOM];
    const char *choices[MOST_MODES + 2], *mode, *chosen = automatic, *problem = NULL;
    BoxField fields[2];
    int modes = 0, count, number;
    settings_read("preview_screen", before, sizeof before);
    choices[0] = automatic;
    while (modes < MOST_MODES && (mode = graphic_mode(modes)) != NULL) {
        mode_label(mode, labels[modes]);
        if (!strcmp(mode, before)) chosen = labels[modes];
        choices[modes + 1] = labels[modes];
        ++modes;
    }
    choices[modes + 1] = NULL;
    if (chosen == automatic) *before = 0;
    count = prepare_fields(fields, choices, modes, chosen);
    if (!box_choices(backdrop, "Preview Screen", fields, count)) return NULL;
    if (fields[count - 1].changed) settings_write("preview_quality", fields[count - 1].value[0] == 'Q' ? "quick" : "fine");
    if (modes && fields[0].changed) {
        for (number = modes; number && strcmp(choices[number], fields[0].value); --number) {}
        if (!use_mode(number ? graphic_mode(number - 1) : "", before)) problem = "The preview screen stays as it was";
    }
    return problem ? problem : settings_failure();
}
