/* The small questions about style sheets that come up while the text is drawn. They stay in memory on DOS, where
   style_sheet.c is loaded only to read, change or write a sheet. */
#include "style_parts.h"
#include "codepage.h"
#include "memory.h"
#include "utf8.h"
#include <string.h>

/* Folds ASCII without involving the host's locale. */
static int folded(int letter) { return letter >= 'A' && letter <= 'Z' ? letter + 'a' - 'A' : letter; }

/* Compares a pair of keys or file names without case. */
int style_same_key(const char *first, const char *second) {
    while (*first && folded((unsigned char)*first) == folded((unsigned char)*second)) { ++first; ++second; }
    return *first == *second;
}

/* Adds another owner of an immutable sheet. */
StyleSheet *style_sheet_keep(StyleSheet *sheet) { if (sheet) ++sheet->uses; return sheet; }

/* Releases an owner and finally the complete sheet. */
void style_sheet_release(StyleSheet *sheet) {
    if (!sheet || --sheet->uses) return;
    memory_free(sheet->styles); memory_free(sheet->details); memory_free(sheet);
}

/* Finds the first definition of a number, as the C++ file reader does. */
const Style *style_find(const StyleSheet *sheet, int code) {
    int number;
    if (sheet) for (number = 0; number < sheet->count; ++number) if (sheet->styles[number].code == code) return sheet->styles + number;
    return NULL;
}

/* Finds the first matching nonempty key. */
const Style *style_find_key(const StyleSheet *sheet, const char *key) {
    int number;
    if (sheet && *key) for (number = 0; number < sheet->count; ++number)
        if (style_same_key(sheet->styles[number].key, key)) return sheet->styles + number;
    return NULL;
}

/* Classifies Word's three ranges of style numbers. */
int style_kind(int code) { return code < 30 ? STYLE_OF_LETTERS : code < 105 ? STYLE_OF_PARAGRAPHS : STYLE_OF_SECTIONS; }

/* Counts a bounded public key string. */
size_t style_key_length(const Style *style) {
    size_t length = 0;
    while (length < sizeof style->key && style->key[length]) ++length;
    return length;
}

/* Word 5.5 mixes up the styles of a sheet that has both a key of one letter and another key starting with it, such as
   N and NO: seen on 2026-12-25, the first style's number overwrote part of another style's formatting. */
const char *style_key_problem(const StyleSheet *sheet, const Style *style) {
    const size_t length = style_key_length(style);
    int number;
    if (!sheet || !length) return NULL;
    for (number = 0; number < sheet->count; ++number) {
        const Style *other = sheet->styles + number;
        const size_t other_length = style_key_length(other);
        if (other->code == style->code || !other_length) continue;
        if (style_same_key(other->key, style->key)) return "Another style already uses this key.";
        if (length != other_length && folded((unsigned char)*other->key) == folded((unsigned char)*style->key))
            return "Word can't use two keys if one starts with the other.";
    }
    return NULL;
}

/* Compares definitions, ignoring structure padding and unused remark bytes. */
int style_same(const Style *first, const Style *second) {
    return first->code == second->code && style_key_length(first) == style_key_length(second) && !memcmp(first->key, second->key, style_key_length(first)) &&
        first->remark_length == second->remark_length && !memcmp(first->remark, second->remark, first->remark_length) &&
        first->letters == second->letters && first->layout == second->layout;
}

/* Writes a signed decimal integer without a formatted-output library. */
void style_number_text(char *text, long value) {
    char digits[12];
    unsigned count = 0;
    unsigned long absolute;
    if (value < 0) { *text++ = '-'; absolute = (unsigned long)(-(value + 1)) + 1; } else absolute = (unsigned long)value;
    do { digits[count++] = (char)('0' + absolute % 10); absolute /= 10; } while (absolute);
    while (count) *text++ = digits[--count];
    *text = 0;
}

/* Supplies the fixed Word name for a known number. */
void style_name(int code, char name[STYLE_NAME_ROOM]) {
    const char *fixed = NULL, *prefix = NULL;
    int number = code;
    switch (code) {
    case 0: fixed = "Normal Character"; break;
    case 13: fixed = "Footnote Ref"; break;
    case 19: fixed = "Page Number"; break;
    case 28: fixed = "Summary Info"; break;
    case 30: fixed = "Normal"; break;
    case 39: fixed = "Footnote"; break;
    case 103: fixed = "Header/Footer"; break;
    case 105: fixed = "Normal Section"; break;
    }
    if (fixed) { strcpy(name, fixed); return; }
    if (code >= 1 && code <= 12) prefix = "Character ";
    if (code >= 31 && code <= 38) { prefix = "Paragraph "; number = code - 30; }
    if (code >= 40 && code <= 87) { prefix = "Paragraph "; number = code - 31; }
    if (code >= 88 && code <= 94) { prefix = "Heading "; number = code - 87; }
    if (code >= 106 && code <= 127) { prefix = "Section "; number = code - 105; }
    name[0] = 0;
    if (prefix) { strcpy(name, prefix); style_number_text(name + strlen(name), number); }
}

/* Converts a remark to UTF-8 without cutting a letter in half. */
void style_remark(const StyleSheet *sheet, const Style *style, char *text, size_t room) {
    size_t used = 0;
    unsigned number;
    if (!room) return;
    for (number = 0; number < style->remark_length && number < STYLE_REMARK; ++number) {
        char bytes[4];
        size_t length = put_letter(bytes, letter_from_byte(style->remark[number], sheet->code_page == 850 ? 850 : 437));
        if (length >= room - used) break;
        memcpy(text + used, bytes, length); used += length;
    }
    text[used] = 0;
}
