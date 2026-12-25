#ifndef EP_FORMATS_H
#define EP_FORMATS_H
/* Word's formats, each different one kept once. All open documents share these tables, so text can move
 * between documents without changing its format numbers. */
#include <stddef.h>
#include <stdint.h>
#include "paragraph_extras.h"

/* Number 0 is empty: Word's default formatting, or no name. */
enum { LETTER_FORMATS, PARAGRAPH_FORMATS, SECTION_FORMATS, NAMES, FORMAT_TABLES };
int formats_open(void);
void formats_close(void);
int format_number(int table, const uint8_t *bytes, size_t length); /* Added if new; -1 without memory. At most 255 bytes. */
/* Valid until the next format_number(). */
const uint8_t *format_bytes(int table, unsigned number, size_t *length);

/* A change, for text whose formats stay in its file. change_number() puts a new one on top of an old one (0 for none)
   and gives both together a number; -1 without memory. */
int change_number(int table, unsigned old_change, const FormatChange *change);
/* The format after a change and all those under it; -1 without memory. A change that isn't possible for this format is
   left out, and if `problem` isn't NULL it gets that PROBLEM_, or 0. */
int format_changed(int table, unsigned format, unsigned change, int *problem);
#endif
