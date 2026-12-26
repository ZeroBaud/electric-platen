/* Saves three times over the opened file, with the old one kept as .BAK, and undoes everything after each: the text
 * must still be there, though the files it came from were renamed. backup_check COPY ORIGINAL (COPY gets changed). */
#include "../src/edit.h"
#include "../src/memory.h"
#include "../src/store.h"
#include "../src/word_file.h"
#include <stdio.h>
#include <string.h>

/* 1 if two files have the same bytes. */
static int same_files(const char *first, const char *second) {
    FILE *one = fopen(first, "rb"), *other = fopen(second, "rb");
    int byte = 0, same = one && other;
    while (same && byte != EOF) { byte = getc(one); same = byte == getc(other); }
    if (one) fclose(one);
    if (other) fclose(other);
    return same;
}

/* Runs the requested document check and returns failure on an error. */
int main(int count, char **arguments) {
    Document document;
    Editor editor;
    const char *problem = NULL;
    uint32_t cursor = 0;
    int round, step;
    if (count != 3 || !store_open(8) || !formats_open()) return 2;
    if (!word_open(&document, arguments[1], &problem)) { puts(problem); return 1; }
    editor_begin(&editor, &document);
    for (round = 0; round < 3 && !problem; ++round) {
        for (step = 0; step < 50; ++step) { cursor = step * 13u % editor.document.length; edit_cursor_moved(&editor); edit_letter(&editor, &cursor, 'z'); }
        if (!word_save(&editor.document, arguments[1], 1, &problem)) break;
        edit_saved(&editor);
        if (same_files(arguments[1], arguments[2])) problem = "the edits weren't saved";
        while (edit_undo(&editor, &cursor) == EDIT_DONE) {}
        if (!problem && !edit_unsaved(&editor)) problem = "undone edits count as saved";
        if (!problem && word_save(&editor.document, arguments[1], 1, &problem) && !same_files(arguments[1], arguments[2])) problem = "undo after saving lost something";
    }
    editor_free(&editor);
    formats_close();
    store_close();
    if (!problem && memory_in_use()) problem = "memory was not freed";
    puts(problem ? problem : "same");
    return problem != NULL;
}
