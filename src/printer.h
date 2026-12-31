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
void printer_beside(const char *name, char *path, size_t room); /* The path of what lies beside the folder "printers": beside the program. */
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
void printer_use_plain(void);                  /* Takes the built-in TTY, whose letters are all as wide. */
int printer_font_shape(int number);            /* SHAPE_MONO, SHAPE_SANS or SHAPE_SERIF: which kind of letters to show it with. */
int printer_fixed_width(int number, int half_points); /* Common width, or zero for proportional fonts. */
int printer_letter_size(int number, int half_points); /* The size in which that font prints, as a printer with fixed letters has only one. */
int printer_letter_width(int font, int bold, int italic, int half_points, uint32_t letter);
int printer_is_measured(void);
int printer_breaks_active(void);
const char *printer_breaks(int enabled);
/* Loads the widths for a while in which nothing else is to be done, without changing how lines break. Returns 0 if `must_stop`
   ended it or they can't be read. printer_breaks(1) is quick from then on, and printer_breaks(0) gives the memory back. */
int printer_load_widths(int (*must_stop)(void));
void printer_use_widths(int is_used); /* Uses the loaded widths, or leaves them loaded but unused. */
/* Ready ASCII widths, valid until eight other looks or a printer change. */
const uint16_t *printer_ready_widths(int font, int size, int bold, int italic, int capitals, int small_capitals);
#endif
