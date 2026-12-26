/* The only resident view choices. File names live in the loaded reader. */
#include "view_settings.h"
ViewSettings view_settings = {1,1,0,0,0,1,1,1,0,0,1,1,1,1,1,1};
const char preferences_save_failed[] = "Cannot save preferences.";

/* Show All describes the three traditional non-printing symbols. */
int view_show_all(const ViewSettings *view) {
    return view->tabs && view->paragraph_marks && view->spaces;
}

/* Show All switches the three together. */
void view_set_all(ViewSettings *view, int enabled) {
    view->tabs = view->paragraph_marks = view->spaces = (uint8_t)(enabled != 0);
}
