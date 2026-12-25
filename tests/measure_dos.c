/* Measures on DOS how much memory the program leaves and how long things take, with a document on the screen.
 * MEASURE FILE adds its results to MEASURE.TXT and saves the document as SAVED.DOC. */
#include "dos16.h"
#include "edit.h"
#include "memory.h"
#include "screen.h"
#include "store.h"
#include "window.h"
#include "word_file.h"
#include "text_file.h"
#include <dos.h>
#include <stdio.h>

enum { PAGES_IN_MEMORY = 32, KEY_TIMES = 12 };
enum { LETTER_KEY = 0x1E61, ENTER_KEY = 0x1C0D, PAGE_DOWN_KEY = 0x5100, PAGE_UP_KEY = 0x4900, END_KEY = 0x7500, HOME_KEY = 0x7700,
       QUIT_KEY = 0x1011, NO_KEY = 0x316E };

/* Milliseconds from the BIOS clock, which ticks 18.2 times a second. */
static unsigned long now(void) { return *(volatile unsigned long __far *)FAR_PLACE(0x46C) * 5493ul / 100; }

/* The largest block DOS could still give, in KB. */
static unsigned free_memory(void) {
    union REGS registers;
    registers.h.ah = 0x48;
    registers.x.bx = 0xFFFF;
    intdos(&registers, &registers);
    return registers.x.bx / 64;
}

/* Leaves a key waiting in the BIOS keyboard buffer. */
static void press(unsigned key) {
    union REGS registers;
    registers.x.ax = 0x0500;
    registers.x.cx = key;
    int86(0x16, &registers, &registers);
}

/* Presses a key some times in a new window, leaves it, and returns the milliseconds that took. `first` comes before it, or 0. */
static unsigned long time_keys(Editor *editor, unsigned first, unsigned key, int times) {
    const unsigned long start = now();
    int number;
    if (first) press(first);
    for (number = 0; number < times; ++number) press(key);
    press(QUIT_KEY);
    if (edit_unsaved(editor) || key == LETTER_KEY || key == ENTER_KEY) press(NO_KEY);
    window_run(editor, "MEASURE.DOC", NULL);
    return now() - start;
}

/* Opens, shows, edits and saves the document, and writes down what that took. */
static int measure(const char *path, FILE *report) {
    const unsigned at_start = free_memory();
    unsigned long start = now(), opening, showing, end, pages, pages_up, letters, enters, saving;
    Document document;
    Editor editor;
    const char *problem = "";
    int saved;
    if (!document_open(&document, path, &problem)) { fprintf(report, "%s: %s\n", path, problem); return 0; }
    opening = now() - start;
    editor_begin(&editor, &document);
    if (!screen_open()) return 0;
    showing = time_keys(&editor, 0, 0, 0);
    pages = time_keys(&editor, 0, PAGE_DOWN_KEY, KEY_TIMES);
    end = time_keys(&editor, 0, END_KEY, 1);
    pages_up = time_keys(&editor, END_KEY, PAGE_UP_KEY, KEY_TIMES);
    letters = time_keys(&editor, 0, LETTER_KEY, KEY_TIMES);
    enters = time_keys(&editor, 0, ENTER_KEY, KEY_TIMES);
    time_keys(&editor, END_KEY, LETTER_KEY, KEY_TIMES);
    start = now();
    saved = word_save(&editor.document, "SAVED.DOC", 0, &problem);
    saving = now() - start;
    screen_close();
    fprintf(report, "%s: %lu letters; DOS had %u KB free at the start, %u KB now; the document used %lu bytes at most\n", path,
            (unsigned long)editor.document.length, at_start, free_memory(), memory_most_used());
    fprintf(report, "  ms: open %lu, first screen %lu, to the end %lu, save %lu (%s)\n", opening, showing, end, saving, saved ? "done" : problem);
    fprintf(report, "  ms for %d: Page Down %lu, Page Up from the end %lu, letters %lu, Enter %lu\n", KEY_TIMES, pages, pages_up, letters, enters);
    fprintf(report, "  pages read %lu, written %lu, failed %d\n", store_reads, store_writes, store_failed());
    editor_free(&editor);
    return saved;
}

int main(int argument_count, char **arguments) {
    FILE *report;
    int done;
    if (argument_count != 2) return 1;
    report = fopen("MEASURE.TXT", "a");
    if (!report) return 1;
    dos_begin();
    done = store_open(PAGES_IN_MEMORY) && formats_open() && measure(arguments[1], report);
    clipping_free();
    formats_close();
    store_close();
    fprintf(report, "  bytes not given back: %lu\n", memory_in_use());
    fclose(report);
    return !done;
}
