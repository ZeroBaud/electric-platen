#ifndef EP_STYLE_FILES_H
#define EP_STYLE_FILES_H
/* The style sheet files a document uses: finding, attaching, changing and saving them. Changes to styles are undo steps
   like any other, but stay in memory until the sheet is saved. */
#include "edit.h"
#include "styles.h"

/* A file a sheet came from. Its versions are numbers of styles.h. */
typedef struct StyleFile {
    char *path;
    uint16_t saved, working;
    uint16_t declined;    /* The version that the user chose not to save. */
} StyleFile;

/* Those that return a problem give NULL if all went well, else a sentence for the user. It is good until the next call. */

/* Finds and reads the sheet that a document just opened names: beside the document, then for the Normal sheet beside
   ep.ini or the built-in one. The document is shown without styles if that fails. */
const char *styles_load(Editor *editor, const char *document_path);
void style_files_free(Editor *editor);

/* Attach the Normal sheet or one of the user's, or detach it: each is one undo step. */
const char *styles_attach_normal(Editor *editor, uint32_t cursor);
const char *styles_attach_file(Editor *editor, uint32_t cursor, const char *document_path, const char *path);
const char *styles_create_file(const char *path);     /* An empty sheet. */
const char *styles_detach(Editor *editor, uint32_t cursor);
/* Takes the last step back for good if it only attached a sheet that nothing used. */
void styles_drop_unused(Editor *editor, uint32_t *cursor);

/* Takes a remark in UTF-8; the sheet's code page must have its letters. */
const char *style_set_remark(const StyleSheet *sheet, Style *style, const char *text);
/* The formatting where the cursor stands, as a style. */
const char *style_at_cursor(const Editor *editor, uint32_t place, int code, Style *style);
int style_next_free(const Editor *editor, int kind);  /* A number the sheet hasn't got, or -1. */
const char *style_put(Editor *editor, uint32_t cursor, const Style *style); /* Adds it, or replaces the one with its number. */
int style_in_use(const Editor *editor, int code);
const char *style_delete(Editor *editor, uint32_t cursor, int code);

/* Files are numbered from 1; 0 is the attached one. */
int style_file_unsaved(const Editor *editor, unsigned after); /* The next file with unsaved changes, or 0. */
const char *style_file_path(const Editor *editor, unsigned file);
void style_file_decline(Editor *editor, unsigned file);
void style_files_reconsider(Editor *editor);          /* Ask about the declined ones again after all. */
const char *style_file_save(Editor *editor, unsigned file);
const char *style_file_save_as(Editor *editor, uint32_t cursor, unsigned file, const char *document_path, const char *path);
int style_normal_path(char *path, size_t room);       /* Where the user's own NORMAL.STY would be. */
/* A name that counts from the document's folder must change when the document is saved in another folder. */
void styles_document_moved(Editor *editor, const char *old_path, const char *new_path);
#endif
