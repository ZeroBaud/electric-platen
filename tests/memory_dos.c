/* Measures on DOS what the program takes from the machine with a document open and on the screen.
 * Writes MEMORY.TXT. Uses the program's own parts; only main.c is replaced by this file. */
#include "memory.h"
#include "screen.h"
#include "window.h"
#include "word_file.h"

#include <crt0.h>
#include <dpmi.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>

unsigned _stklen = 32 * 1024; /* All as in main.c. */
char **__crt0_glob_function(char *argument) { (void)argument; return NULL; }
void __crt0_load_environment_file(char *program) { (void)program; }

/* Leaves a key waiting in the BIOS keyboard buffer, which holds 15. */
static void press(unsigned scan_and_letter) {
    __dpmi_regs registers = {0};
    registers.x.ax = 0x0500;
    registers.x.cx = scan_and_letter;
    __dpmi_int(0x16, &registers);
}

/* Presses a key some times, leaves without saving, and returns the milliseconds it all took. */
static unsigned long time_keys(Editor *editor, const char *name, unsigned key, int times) {
    uclock_t start;
    int number;
    for (number = 0; number < times; ++number) press(key);
    press(0x1011); /* Ctrl+Q */
    if (edit_unsaved(editor) || key < 0x4700) press('n');
    start = uclock();
    window_run(editor, name);
    return (unsigned long)((uclock() - start) * 1000 / UCLOCKS_PER_SEC);
}

/* The largest free block below 640 KB, in KB. */
static unsigned low_memory_free(void) {
    __dpmi_regs registers = {0};
    registers.x.ax = 0x4800;
    registers.x.bx = 0xFFFF;
    __dpmi_int(0x21, &registers);
    return registers.x.bx / 64;
}

int main(int argument_count, char **arguments) {
    enum { KEY_TIMES = 12, LETTER_KEY = 0x1E61, PAGE_DOWN_KEY = 0x5100, ENTER_KEY = 0x1C0D };
    Document document;
    Editor editor;
    __dpmi_free_mem_info information;
    const char *problem;
    uclock_t start;
    unsigned long read_time, show_time, letters_time, pages_time, enters_time, save_time;
    unsigned low_free;
    int saved;
    FILE *report;
    if (argument_count != 2) return 1;
    uclock(); /* The first call sets the timer. */
    start = uclock();
    if (!word_read(&document, arguments[1], &problem)) return 1;
    read_time = (unsigned long)((uclock() - start) * 1000 / UCLOCKS_PER_SEC);
    editor_begin(&editor, &document);
    if (!screen_open()) return 1;
    show_time = time_keys(&editor, arguments[1], PAGE_DOWN_KEY, 0);
    pages_time = time_keys(&editor, arguments[1], PAGE_DOWN_KEY, KEY_TIMES);
    letters_time = time_keys(&editor, arguments[1], LETTER_KEY, KEY_TIMES);
    enters_time = time_keys(&editor, arguments[1], ENTER_KEY, KEY_TIMES);
    start = uclock();
    saved = word_write(&editor.document, "SAVED.DOC", &problem);
    save_time = (unsigned long)((uclock() - start) * 1000 / UCLOCKS_PER_SEC);
    __dpmi_get_free_memory_information(&information);
    low_free = low_memory_free();
    screen_close();
    report = fopen("MEMORY.TXT", "w");
    if (!report) return 1;
    fprintf(report, "extended memory: %lu KB used by the program of %lu KB\n",
            (information.total_number_of_physical_pages - information.total_number_of_free_pages) * 4,
            information.total_number_of_physical_pages * 4);
    fprintf(report, "low memory: %u KB free of about 632; program's own addresses: %lu KB\n",
            low_free, (unsigned long)sbrk(0) / 1024);
    fprintf(report, "asked for by the program: %lu bytes now, %lu at most\n",
            (unsigned long)memory_in_use(), (unsigned long)memory_most_used());
    fprintf(report, "ms: reading %lu, showing %lu, saving %lu (%s)\n", read_time, show_time, save_time, saved ? "done" : problem);
    fprintf(report, "ms for each: letter %lu, Enter %lu, Page Down %lu\n", (letters_time - show_time) / KEY_TIMES,
            (enters_time - show_time) / KEY_TIMES, (pages_time - show_time) / KEY_TIMES);
    fclose(report);
    editor_free(&editor);
    return memory_in_use() != 0;
}
