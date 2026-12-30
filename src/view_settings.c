/* The only resident view choices. File names live in the loaded reader. */
#include "view_settings.h"
ViewSettings view_settings = {1,1,0,1,0,1,1,1,0,0,1,1,1,1,1,1,1};
const char preferences_save_failed[] = "Cannot save preferences.";

/* Show All includes hidden text as well as the non-printing symbols. */
int view_show_all(const ViewSettings *view) {
    return view->tabs && view->paragraph_marks && view->spaces && view->hidden_text;
}

/* Keep the four choices together when Show All changes. */
void view_set_all(ViewSettings *view, int enabled) {
    view->hidden_text = view->tabs = view->paragraph_marks = view->spaces = (uint8_t)(enabled != 0);
}
