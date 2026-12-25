#ifndef EP_UTF8_H
#define EP_UTF8_H
/* Letters of the screen's own texts, which are UTF-8. A document's letters are bytes; see codepage.h. */
#include <stddef.h>
#include <stdint.h>
/* The letter at a place in a text, and how many bytes it takes. */
uint32_t letter_at(const char *text, size_t length, size_t place, size_t *size);
size_t put_letter(char *text, uint32_t letter); /* Writes at most 4 bytes; returns how many. */
#endif
