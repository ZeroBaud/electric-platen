#ifndef EP_STYLE_PARTS_H
#define EP_STYLE_PARTS_H
/* What style_lookup.c shares with style_sheet.c. */
#include "style_sheet.h"
int style_same_key(const char *first, const char *second); /* Capitals and small letters are the same. */
size_t style_key_length(const Style *style);
/* What is wrong with a style's key beside those of a sheet's other styles, or NULL. */
const char *style_key_problem(const StyleSheet *sheet, const Style *style);
void style_number_text(char *text, long value);            /* Writes a decimal number. */
#endif
