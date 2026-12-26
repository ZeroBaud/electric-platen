/* Word 5.5 mixes up styles if a one-letter key and a longer key start alike: such keys must be refused. */
#include "../src/style_parts.h"
#include "../src/memory.h"
#include "../src/store.h"
#include "../src/document.h"
#include <stdio.h>
#include <string.h>

/* Says whether a new style may have a key beside those of a sheet. */
static int is_allowed(const StyleSheet *sheet, const char *key) {
    const char *problem;
    StyleSheet *changed;
    Style style;
    if (!style_plain(60, &style)) return -1;
    strcpy(style.key, key);
    changed = style_sheet_change(sheet, &style, style.code, &problem);
    if (!changed) return 0;
    style_sheet_release(changed);
    return 1;
}

int main(void) {
    static const struct { const char *key; int allowed; } cases[] = {
        {"N", 0}, {"NO", 0}, {"no", 0}, {"H", 0}, {"h", 0}, {"H1", 0}, {"H4", 1}, {"X", 1}, {"XN", 1}, {"", 1}
    };
    const char *problem = NULL;
    StyleSheet *sheet;
    unsigned number;
    int okay = 1;
    if (!store_open(8) || !formats_open()) return 2;
    sheet = style_sheet_normal(&problem); /* It has N, T, Q, L, E, H1, H2 and H3. */
    if (!sheet) { puts(problem); return 2; }
    for (number = 0; number < sizeof cases / sizeof *cases; ++number)
        if (is_allowed(sheet, cases[number].key) != cases[number].allowed) { printf("key \"%s\"\n", cases[number].key); okay = 0; }
    style_sheet_release(sheet);
    formats_close();
    store_close();
    if (memory_in_use()) { puts("memory was not freed"); okay = 0; }
    if (okay) puts("same");
    return !okay;
}
