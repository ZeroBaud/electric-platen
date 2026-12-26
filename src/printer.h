#ifndef EP_PRINTER_H
#define EP_PRINTER_H
/* The chosen printer: its name and its fonts, from an .epf file. printers/README.md explains those files. */
#include <stddef.h>
#include <stdint.h>

enum { SHAPE_MONO, SHAPE_SANS, SHAPE_SERIF };
enum { PRINTER_NAME_ROOM = 41, MOST_PRINTER_FONTS = 64 };

/* Finds the folder "printers" beside the program, or else in the current folder, and takes the remembered printer.
   Without that folder the built-in TTY stays. Returns what to tell the user, or NULL. */
const char *printer_begin(const char *program);
void printer_end(void);                        /* Gives the memory back. */
const char *printer_name(void);
const char *printer_file(void);                /* For printer_choose(); empty for the built-in TTY. */
void printer_font_folder(char *path, size_t room); /* Where the shapes of letters are: "fonts" beside the folder "printers". */
int printer_font_count(void);
int printer_font(int place, const char **name); /* The number that Word stores for the font at a place in the list. */
const char *printer_font_name(int number);     /* NULL if this printer hasn't got that font. */

/* All printers of the folder, sorted by the names of their files. */
typedef struct {
    char (*files)[PRINTER_NAME_ROOM];
    char (*names)[PRINTER_NAME_ROOM];
    int count, room;
} PrinterList;
const char *printer_list(PrinterList *list);   /* Returns what is wrong, or NULL. Free the list in either case. */
void printer_list_free(PrinterList *list);
const char *printer_choose(const char *file);  /* The same. The printer before stays if this one can't be read. */
int printer_font_shape(int number);            /* SHAPE_MONO, SHAPE_SANS or SHAPE_SERIF: which kind of letters to show it with. */
int printer_letter_width(int font, int bold, int italic, int half_points, uint32_t letter);
int printer_is_measured(void);
int printer_breaks_active(void);
const char *printer_breaks(int enabled);
#endif
