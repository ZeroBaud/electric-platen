/* Electric Platen: opens the Word document named on the command line and shows it. */
#include "screen.h"
#include "viewer.h"
#include "word_file.h"

#include <stdio.h>

#ifdef __DJGPP__
#include <crt0.h>
/* DJGPP asks for 512 KB of stack unless told otherwise. */
unsigned _stklen = 32 * 1024;
/* These two would add start-up code for wildcards and for a settings file; we use neither. */
char **__crt0_glob_function(char *argument) { (void)argument; return NULL; }
void __crt0_load_environment_file(char *program) { (void)program; }
#endif

/* A line for the user when there is no screen of ours. */
static int stop_with(const char *message) {
    fputs(message, stderr);
    fputs("\n", stderr);
    return 1;
}

int main(int argument_count, char **arguments) {
    Document document;
    const char *problem;
    if (argument_count != 2) return stop_with("Give the name of one Word document.");
    if (!word_read(&document, arguments[1], &problem)) return stop_with(problem);
    if (!screen_open()) {
        document_free(&document);
        return stop_with("Electric Platen can't use this screen.");
    }
    viewer_run(&document, arguments[1]);
    screen_close();
    document_free(&document);
    return 0;
}
