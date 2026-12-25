#ifndef EP_STYLE_FORMS_H
#define EP_STYLE_FORMS_H
/* Nested definition forms change only the supplied style on acceptance. */
#include "style_boxes.h"
const char *style_form(const Backdrop *backdrop, Style *style, int form);
enum { STYLE_CHARACTERS, STYLE_PARAGRAPH, STYLE_TABS, STYLE_BORDERS, STYLE_POSITION,
       STYLE_RUNNING, STYLE_SECTION, STYLE_MARGINS, STYLE_NUMBERS, STYLE_RUNNING_POSITIONS };
#endif
