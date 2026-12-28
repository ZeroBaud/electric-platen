/* The boxes Format Character and Format Paragraph. */
#include "format_box.h"
#include "form_fields.h"
#include "font_lists.h"
#include "memory.h"
#include <string.h>

/* Apply only accepted changed fields, returning all draft memory on every exit. */
int format_box(const Backdrop *backdrop, Editor *editor, uint32_t cursor, uint32_t from, uint32_t to, int paragraphs) {
    FormatDraft *draft = memory_resize(NULL, sizeof *draft);
    int values[MOST_PROPERTIES], common[MOST_PROPERTIES], field, accepted, result = EDIT_NOTHING;
    int count = paragraphs ? (int)PARAGRAPH_PROPERTIES : (int)LETTER_PROPERTIES;
    if (!draft) return EDIT_NO_ROOM;
    memset(draft, 0, sizeof *draft);
    if (paragraphs) {
        edit_paragraph_values(editor, from, to, common);
        paragraph_fields(draft->fields, common);
        accepted = box_fields(backdrop, "Format Paragraph", draft->fields, count,
                              "You can type any size, such as 2 cm or 18 pt.");
    } else {
        /* What the selected letters don't share is left open. The lists still offer what the first letter has. */
        int first[MOST_PROPERTIES];
        edit_letter_values(editor, from, to, common);
        edit_letter_values(editor, from, from < to ? from + 1 : from, first);
        character_fields(draft, common, first);
        accepted = box_fields(backdrop, "Format Character", draft->fields, count, "You can type any size, such as 10.5");
    }
    for (field = 0; field < MOST_PROPERTIES; ++field) values[field] = MIXED;
    if (accepted) {
        result = EDIT_DONE; /* Even if nothing was changed: the user chose OK. */
        for (field = 0; field < count; ++field) {
            int value;
            BoxField *entry = &draft->fields[field];
            if (!entry->changed || !*entry->value) continue;
            if (paragraphs && paragraph_value(field, entry->value, &value)) values[field] = value;
            else if (!paragraphs && character_value(field, entry->value, &value)) values[character_properties[field]] = value;
        }
        for (field = 0; field < count && values[field] == MIXED; ++field) {}
        if (field != count) result = paragraphs ? edit_format_paragraphs(editor, cursor, from, to, values) :
                                                edit_format_letters(editor, cursor, from, to, values);
    }
    memory_free(draft);
    return result;
}
