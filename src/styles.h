#ifndef EP_STYLES_H
#define EP_STYLES_H
/* How text looks whose format only names a style. Every version of a style sheet that a document has used keeps a number,
   so that undo can go back to it and changes made with it stay as they were. 0 stands for no sheet. */
#include "formats.h"
#include "style_sheet.h"

unsigned styles_add(StyleSheet *sheet);           /* Takes over one use of the sheet. 0 without memory; then it is released. */
const StyleSheet *styles_sheet(unsigned number);  /* NULL for 0. */
void styles_close(void);
unsigned styles_closings(void); /* Changes when formats and sheets may get other meanings, for those who remember any. */

/* Each gives the number of the format to show for a stored one; the same number if no style has a say in it. */
/* Letters without a format take their paragraph's. */
unsigned shown_letters(unsigned sheet, unsigned format, unsigned paragraph_format);
unsigned shown_paragraph(unsigned sheet, unsigned format);
unsigned shown_section(unsigned sheet, unsigned format);
/* The letter format that a paragraph's style gives, also when the paragraph was changed directly later; 0 for none. */
unsigned letters_of_paragraph(unsigned sheet, unsigned paragraph_format);

/* Turns a format that names a style into one that says everything itself, before it is changed directly. It still says
   which style it came from. `letters` is what letters_of_paragraph() gives, for a letter format. Returns the new length. */
size_t styles_make_direct(int table, unsigned sheet, unsigned letters, uint8_t *bytes, size_t length);
#endif
