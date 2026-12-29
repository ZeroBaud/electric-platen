#ifndef EP_VIEW_SETTINGS_H
#define EP_VIEW_SETTINGS_H
/* One byte per choice; these never belong to document history. */
#include <stdint.h>
typedef struct {
    uint8_t splash_screen, mouse, layout, printed_breaks, ruler, ribbon, status_bar;
    uint8_t tabs, paragraph_marks, spaces, menu, window_borders, message_bar;
    uint8_t horizontal_scroll, vertical_scroll, line_numbers;
    uint8_t hidden_text; /* Show stored hidden letters; paper always leaves them out. */
} ViewSettings;
extern ViewSettings view_settings;
extern const char preferences_save_failed[]; /* A returned message must outlive the loaded box. */
void view_load(void);
int view_save(void); /* The view and the colors, in one go. 0 if that failed. */
int view_show_all(const ViewSettings *view);
void view_set_all(ViewSettings *view, int enabled);
#endif
