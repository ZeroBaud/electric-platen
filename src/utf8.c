/* Letters of the screen's own texts, which are UTF-8. A document's letters are bytes; see codepage.h. */
#include "utf8.h"

uint32_t letter_at(const char *text, size_t length, size_t place, size_t *size) {
    const uint8_t first = (uint8_t)text[place];
    const size_t wanted = first < 0xC0 ? 1 : first < 0xE0 ? 2 : first < 0xF0 ? 3 : 4;
    uint32_t letter;
    size_t part;
    *size = 1;
    if (wanted == 1 || wanted > length - place) return first;
    letter = first & (0x7Fu >> wanted); /* The first byte's own bits. */
    for (part = 1; part < wanted; ++part) letter = letter << 6 | ((uint8_t)text[place + part] & 0x3F);
    *size = wanted;
    return letter;
}

size_t put_letter(char *text, uint32_t letter) {
    const size_t size = letter < 0x80 ? 1 : letter < 0x800 ? 2 : letter < 0x10000 ? 3 : 4;
    size_t part;
    if (size == 1) {
        text[0] = (char)letter;
        return 1;
    }
    /* Six bits in each following byte, last byte first; the rest goes behind the size mark. */
    for (part = size - 1; part > 0; --part) {
        text[part] = (char)(0x80 | (letter & 0x3F));
        letter >>= 6;
    }
    text[0] = (char)((0xF00u >> size & 0xFF) | letter);
    return size;
}
