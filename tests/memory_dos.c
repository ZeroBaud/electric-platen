/* Measures on DOS what the program takes from the machine with a document open and on the screen.
 * Writes MEMORY.TXT. Uses the program's own parts; only main.c is replaced by this file. */
#include "memory.h"
#include "screen.h"
#include "viewer.h"
#include "word_file.h"

#include <crt0.h>
#include <dpmi.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>

unsigned _stklen = 32 * 1024; /* All as in main.c. */
char **__crt0_glob_function(char *argument) { (void)argument; return NULL; }
void __crt0_load_environment_file(char *program) { (void)program; }

/* Leaves an Escape waiting in the BIOS keyboard buffer, so that the viewer draws once and stops. */
static void press_escape(void) {
    __dpmi_regs registers = {0};
    registers.x.ax = 0x0500;
    registers.x.cx = 0x011B;
    __dpmi_int(0x16, &registers);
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
    Document document;
    __dpmi_free_mem_info information;
    const char *problem;
    clock_t start, read_time, show_time;
    unsigned low_free;
    FILE *report;
    if (argument_count != 2) return 1;
    start = clock();
    if (!word_read(&document, arguments[1], &problem)) return 1;
    read_time = clock() - start;
    if (!screen_open()) return 1;
    press_escape();
    start = clock();
    viewer_run(&document, arguments[1]);
    show_time = clock() - start;
    __dpmi_get_free_memory_information(&information);
    low_free = low_memory_free();
    screen_close();
    report = fopen("MEMORY.TXT", "w");
    if (!report) return 1;
    fprintf(report, "extended memory: %lu KB in all, %lu KB free, %lu KB used by the program\n",
            information.total_number_of_physical_pages * 4, information.total_number_of_free_pages * 4,
            (information.total_number_of_physical_pages - information.total_number_of_free_pages) * 4);
    fprintf(report, "low memory: %u KB free of about 632\n", low_free);
    fprintf(report, "program's own addresses: %lu KB\n", (unsigned long)sbrk(0) / 1024);
    fprintf(report, "asked for by the document: %lu bytes now, %lu at most\n",
            (unsigned long)memory_in_use(), (unsigned long)memory_most_used());
    fprintf(report, "reading took %lu ms, showing %lu ms\n",
            (unsigned long)(read_time * 1000 / CLOCKS_PER_SEC), (unsigned long)(show_time * 1000 / CLOCKS_PER_SEC));
    fclose(report);
    document_free(&document);
    return 0;
}
