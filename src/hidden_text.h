#ifndef EP_HIDDEN_TEXT_H
#define EP_HIDDEN_TEXT_H
/* Hidden ranges are read from the piece table, never copied into a second document. */
#include "document.h"
int hidden_range(TextReader *reader, uint32_t place, uint32_t *from, uint32_t *until);
int hidden_between(TextReader *reader, uint32_t from, uint32_t until);
int hidden_visible_byte(TextReader *reader, uint32_t place, int backwards);
int hidden_erase_range(const Document *document, uint32_t cursor, int backwards, uint32_t *from, uint32_t *until);
#endif
