/* The scanning of scan.h in C, for systems other than DOS. */
#include "scan.h"

#ifndef __WATCOMC__
unsigned scan_ascii(const uint8_t *bytes, unsigned count) {
    unsigned number = 0;
    while (number < count && bytes[number] >= 0x20 && bytes[number] <= 0x7E) ++number;
    return number;
}

/* Fits ASCII letters without overflowing the same unsigned words used on DOS. */
uint32_t scan_widths(const uint8_t *bytes, const uint16_t *table, unsigned count, unsigned room) {
    unsigned taken = 0, used = 0, letter;
    while (taken < count && (letter = bytes[taken]) >= 32 && letter <= 126 && table[letter - 32] <= room - used) {
        used += table[letter - 32]; ++taken;
    }
    return ((uint32_t)used << 16) | taken;
}

/* Remembers the last space while scanning ordinary bytes. */
unsigned scan_last_space(const uint8_t *bytes, unsigned count) {
    unsigned offset, last = 0;
    for (offset = 0; offset < count; ++offset) if (bytes[offset] == ' ') last = offset + 1;
    return last;
}

unsigned scan_back_to_mark(const uint8_t *bytes, unsigned count) {
    while (count && bytes[count - 1] != 0x0A && bytes[count - 1] != 0x0C) --count;
    return count;
}

/* Counts the spaces among printable bytes. */
unsigned scan_count_spaces(const uint8_t *bytes, unsigned count) {
    unsigned found = 0;
    for (; count; --count, ++bytes) found += *bytes < 0x21;
    return found;
}

/* Counts printable bytes, including spaces, before a control byte. */
unsigned scan_printable(const uint8_t *bytes, unsigned count) {
    unsigned number = 0;
    while (number < count && bytes[number] >= ' ') ++number;
    return number;
}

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
