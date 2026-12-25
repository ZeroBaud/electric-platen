#ifndef EP_CODEPAGE_H
#define EP_CODEPAGE_H
/* DOS code pages 437 and 850. Bytes below 32 stay control letters. */
#include <stdint.h>
uint32_t letter_from_byte(uint8_t byte, int code_page);
int byte_from_letter(uint32_t letter, int code_page); /* -1 if the page hasn't got it. */
#endif
