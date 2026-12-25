/* Electric Platen: edit the Word document named on the command line. */
#include "screen.h"
#include "window.h"
#include "word_file.h"
#include "memory.h"
#include <stdio.h>
#include <errno.h>
#include <unistd.h>

#ifdef __DJGPP__
#include <crt0.h>
/* DJGPP asks for 512 KB of stack unless told otherwise. */
unsigned _stklen = 32 * 1024;
/* Do not add startup code for wildcard expansion. */
char **__crt0_glob_function(char *argument) { (void)argument; return NULL; }
/* Do not add startup code for a settings file. */
void __crt0_load_environment_file(char *program) { (void)program; }
#endif

/* Explain a failure before opening, or after closing, our screen. */
static int stop_with(const char *message) {
    fputs(message, stderr);
    fputs("\n", stderr);
    return 1;
}

/* Make the single empty paragraph and Word's default five-column tab width. */
static int new_document(Document *document) {
    Paragraph heading = { 0 };
    Paragraph *paragraph;
    document_begin(document);
    document->code_page = 437;
    document->options[4] = 720 & 255;
    document->options[5] = 720 >> 8;
    if (!document->letter_formats.count || !document->paragraph_formats.count ||
        !document->section_formats.count || !document->names.count) return 0;
    paragraph = paragraph_new(&heading, NULL, NULL, NULL);
    if (!paragraph) return 0;
    if (!document_replace(document, 0, 0, NULL, 1, &paragraph)) {
        memory_free(paragraph);
        return 0;
    }
    return 1;
}

/* Distinguish a missing file from an existing file which cannot be read. */
static int open_document(Document *document, const char *path, const char **problem) {
    if (access(path, F_OK) == 0) return word_read(document, path, problem);
    if (errno != ENOENT) {
        *problem = "Can't open this file.";
        return 0;
    }
    if (new_document(document)) return 1;
    document_free(document);
    *problem = "Not enough memory for a new document.";
    return 0;
}

/* Give ownership to the editor and release it after the screen is restored. */
int main(int argument_count, char **arguments) {
    Document document;
    Editor editor;
    const char *problem;
    if (argument_count != 2) return stop_with("Give the name of one Word document.");
    if (!open_document(&document, arguments[1], &problem)) return stop_with(problem);
    editor_begin(&editor, &document);
    if (!screen_open()) {
        editor_free(&editor);
        return stop_with("Electric Platen can't use this screen.");
    }
    window_run(&editor, arguments[1]);
    screen_close();
    editor_free(&editor);
    return 0;
}
