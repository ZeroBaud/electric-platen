/* The scanning of scan.h in C, for systems other than DOS. */
#include "scan.h"

#ifndef __WATCOMC__
unsigned scan_word(const uint8_t *bytes, unsigned count) {
    unsigned number = 0;
    while (number < count && bytes[number] > ' ') ++number;
    return number;
}

unsigned scan_to_mark(const uint8_t *bytes, unsigned count) {
    unsigned number = 0;
    while (number < count && bytes[number] != 0x0A && bytes[number] != 0x0C) ++number;
    return number;
}
#endif
