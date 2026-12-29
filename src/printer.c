/* Reading printer descriptions. A file is read once from beginning to end, and its names are kept; letter widths are loaded only while printed breaks need them. */
#include "printer.h"
#include "folder.h"
#include "memory.h"
#include "settings.h"
#include "codepage.h"

#include <fcntl.h>
#include <string.h>
#include <unistd.h>

#ifndef O_BINARY
#define O_BINARY 0
#endif

enum { WORD_ROOM = 64, END_OF_FILE = -1, FOLDER_ROOM = 260 };

typedef struct {
    uint8_t number;              /* Word's number for it. */
    char name[PRINTER_NAME_ROOM];
    uint8_t shape;               /* Its family. */
    uint16_t pitch;              /* Letters to an inch, or 0 if they have different widths. */
    uint16_t every;              /* The width that all letters have, or 0. */
    uint16_t *widths[4];         /* Of each letter: regular, bold, italic, bold italic. NULL until they are needed. */
} PrinterFont;

/* A printer description. */
typedef struct {
    char name[PRINTER_NAME_ROOM];
    PrinterFont *fonts;
    int count;
    uint8_t stand_ins[64];       /* For each of Word's font numbers, the one to use instead. */
    int measured;                /* 1 if lines break differently than with ten letters to an inch. */
    int has_loaded;              /* 1 while its widths are in memory. */
} Printer;

/* A description while it is read. */
typedef struct {
    int loads_widths, is_stopped; /* The second is 1 if a key ended the reading. */
    int file, used, place;
    int next;                /* The letter to come, or END_OF_FILE. */
    char word[WORD_ROOM];
    char bytes[512];
    Printer printer;
    uint8_t has_pitch[MOST_PRINTER_FONTS], has_widths[MOST_PRINTER_FONTS], is_known[MOST_PRINTER_FONTS]; /* By number. */
} Description;

static int keep_widths;
static int (*stop_reading)(void); /* While widths are loaded ahead: 1 if a key waits. */
static char chosen_file[PRINTER_NAME_ROOM];
static Printer chosen;       /* Without fonts it is the built-in TTY. */
static char *printer_folder; /* With a separator at its end, or NULL if there is none. */
static char start_message[96 + 2 * PRINTER_NAME_ROOM];
static const char no_memory[] = "There isn't enough memory for this printer.";

/* One ready ASCII alphabet and the exact look used to round its widths. */
typedef struct {
    uint16_t widths[95]; /* Paper units for bytes 32 through 126. */
    int font, size, flags; /* Font, half points, and bold/italic/capital flags. */
    int valid; /* Set only after the whole alphabet is ready. */
} ReadyWidths;
static ReadyWidths *ready_widths; /* Eight alphabets, allocated on first use. */
static unsigned last_widths; /* Most recently used alphabet, checked first. */
static unsigned next_widths; /* Next alphabet to replace. */

/* Discards alphabets whenever a printer or its loaded metrics changes. */
static void forget_ready_widths(void) {
    memory_free(ready_widths);
    ready_widths = NULL;
    next_widths = last_widths = 0;
}

/* Gives back all width tables and font names. */
static void free_printer(Printer *printer) {
    int font, style;
    forget_ready_widths();
    for (font = 0; font < printer->count; ++font)
        for (style = 0; style < 4; ++style) memory_free(printer->fonts[font].widths[style]);
    memory_free(printer->fonts);
    memset(printer, 0, sizeof *printer);
}

/* Finds a compact index for letters in either document code page. */
static int width_index(uint32_t letter) {
    int byte, index = 256;
    if (letter < 256) return (int)letter;
    for (byte = 128; byte < 256; ++byte) {
        uint32_t known = letter_from_byte((uint8_t)byte, 437);
        if (known < 256) continue;
        if (known == letter) return index;
        ++index;
    }
    if (letter == 8215) return index + 1;
    if (letter == 305) return index; /* Code page 850's dotless i. */
    return -1;
}

/* Finds a font already declared in this description. */
static PrinterFont *font_number(Printer *printer, int number) {
    int place;
    for (place = 0; place < printer->count; ++place)
        if (printer->fonts[place].number == number) return &printer->fonts[place];
    return NULL;
}

/* ---- Words of a description ---- */

/* Goes on to the next letter. */
static void step(Description *description) {
    if (description->place == description->used) {
        if (stop_reading && stop_reading()) description->is_stopped = 1;
        description->used = description->is_stopped ? 0 : (int)read(description->file, description->bytes, sizeof description->bytes);
        description->place = 0;
        if (description->used <= 0) { description->used = 0; description->next = END_OF_FILE; return; }
    }
    description->next = (uint8_t)description->bytes[description->place++];
}

/* 1 at a blank that isn't the end of the line. */
static int at_blank(const Description *description) {
    return description->next == ' ' || description->next == '\t' || description->next == '\r';
}

/* Reads a word of this line, or a text in quotes. A longer one loses its end. Returns 0 if the line has no more. */
static int next_word(Description *description) {
    size_t length = 0;
    int is_quoted;
    while (at_blank(description)) step(description);
    if (description->next == '\n' || description->next == END_OF_FILE) return 0;
    is_quoted = description->next == '"';
    if (is_quoted) step(description);
    while (description->next != END_OF_FILE && (is_quoted ? description->next != '"' : description->next != '\n' && !at_blank(description))) {
        if (is_quoted && description->next == '\\') step(description);
        if (length < WORD_ROOM - 1) description->word[length++] = (char)description->next;
        step(description);
    }
    if (is_quoted) step(description);
    description->word[length] = 0;
    return 1;
}

/* Reads a whole number of this line that must lie within bounds. */
static int next_number(Description *description, long low, long high, long *number) {
    const char *text = description->word;
    if (!next_word(description) || !*text) return 0;
    for (*number = 0; *text; ++text) {
        if (*text < '0' || *text > '9' || *number > 9999999L) return 0;
        *number = *number * 10 + *text - '0';
    }
    return *number >= low && *number <= high;
}

/* Reads the number of a font that a line before has described. */
static int next_font(Description *description, long *number) {
    return next_number(description, 0, MOST_PRINTER_FONTS - 1, number) && description->is_known[*number];
}

/* Keeps a name, which must be printable ASCII. */
static int keep_name(char *name, const char *word) {
    const char *letter;
    if (!*word) return 0;
    for (letter = word; *letter; ++letter) if (*letter < 32 || *letter > 126) return 0;
    strncpy(name, word, PRINTER_NAME_ROOM - 1);
    name[PRINTER_NAME_ROOM - 1] = 0;
    return 1;
}

/* ---- Lines of a description. Each returns what is wrong, or NULL. ---- */

/* font NUMBER "NAME" PITCH HALF-POINTS */
static const char *read_font(Description *description) {
    static const char problem[] = "Invalid or duplicate printer font";
    Printer *printer = &description->printer;
    PrinterFont *fonts;
    long number, pitch, size;
    if (!next_number(description, 0, MOST_PRINTER_FONTS - 1, &number) || description->is_known[number] || !next_word(description)) return problem;
    fonts = memory_resize(printer->fonts, (size_t)(printer->count + 1) * sizeof *fonts);
    if (!fonts) return no_memory;
    printer->fonts = fonts;
    memset(&fonts[printer->count], 0, sizeof *fonts);
    fonts[printer->count].number = (uint8_t)number;
    if (!keep_name(fonts[printer->count].name, description->word)) return *description->word ? "Font names must be ASCII" : problem;
    if (!next_number(description, 0, 1000, &pitch) || !next_number(description, 1, 255, &size)) return problem;
    fonts[printer->count].pitch = (uint16_t)pitch;
    if (pitch != 10) printer->measured = 1;
    ++printer->count;
    description->is_known[number] = 1;
    description->has_pitch[number] = pitch > 0;
    return NULL;
}

/* use NUMBER for FIRST LAST */
static const char *read_stand_in(Description *description) {
    long number, first, last;
    const int fine = next_font(description, &number) && next_word(description) && !strcmp(description->word, "for") &&
                     next_number(description, 0, MOST_PRINTER_FONTS - 1, &first) && next_number(description, first, MOST_PRINTER_FONTS - 1, &last);
    if (fine) for (; first <= last; ++first)
        if (!description->is_known[first]) description->printer.stand_ins[first] = (uint8_t)number;
    return fine ? NULL : "Invalid stand-in font";
}

/* every-letter NUMBER WIDTH */
static const char *read_every_letter(Description *description) {
    long number, width;
    if (!next_font(description, &number) || !next_number(description, 1, 5000, &width)) return "Invalid font width";
    description->has_widths[number] = 1;
    description->printer.measured = 1;
    font_number(&description->printer, (int)number)->every = (uint16_t)width;
    return NULL;
}

/* shape NUMBER mono, sans or serif */
static const char *read_shape(Description *description) {
    static const char *const shapes[] = {"mono", "sans", "serif"}; /* In the order of SHAPE_MONO and so on. */
    long number;
    int shape;
    PrinterFont *font;
    if (!next_font(description, &number) || !next_word(description)) return "Invalid font shape";
    for (shape = 0; shape < 3 && strcmp(description->word, shapes[shape]); ++shape) {}
    font = font_number(&description->printer, (int)number);
    if (shape == 3 || !font) return "Invalid font shape";
    font->shape = (uint8_t)shape;
    return NULL;
}

/* widths NUMBER STYLE FIRST-LETTER WIDTH... */
static const char *read_widths(Description *description) {
    static const char problem[] = "Invalid font widths";
    const char *word = description->word;
    long number, letter, width;
    int is_regular, style;
    uint32_t count = 0;
    PrinterFont *font;
    if (!next_font(description, &number) || !next_word(description)) return problem;
    is_regular = !strcmp(word, "regular");
    if (!is_regular && strcmp(word, "bold") && strcmp(word, "italic") && strcmp(word, "bold-italic")) return problem;
    style = is_regular ? 0 : !strcmp(word, "bold") ? 1 : !strcmp(word, "italic") ? 2 : 3;
    font = font_number(&description->printer, (int)number);
    if (description->loads_widths && !font->widths[style]) {
        font->widths[style] = memory_resize(NULL, 352u * sizeof(uint16_t));
        if (!font->widths[style]) return no_memory;
        memset(font->widths[style], 0, 352u * sizeof(uint16_t));
    }
    if (!next_number(description, 32, 0x10FFFFL, &letter)) return problem;
    for (;; ++count) {
        if (stop_reading && stop_reading()) { description->is_stopped = 1; return problem; } /* Finding a letter's place can take long. */
        while (at_blank(description)) step(description);
        if (description->next == '\n' || description->next == END_OF_FILE) break;
        if (!next_number(description, 1, 5000, &width)) return problem;
        if (description->loads_widths) {
            int index = width_index((uint32_t)letter + count);
            if (index >= 0 && index < 352) font->widths[style][index] = (uint16_t)width;
        }
    }
    if (!count) return problem;
    if (is_regular && letter == 32) { description->has_widths[number] = 1; description->printer.measured = 1; } /* It has at least a space. */
    return NULL;
}

/* Reads one line after its first word. */
static const char *read_line(Description *description, int *has_version) {
    const char *word = description->word, *problem = NULL;
    long number;
    if (!strcmp(word, "ep-printer-fonts")) {
        if (*has_version || !next_number(description, 1, 1, &number)) problem = "Unsupported font description version";
        *has_version = 1;
    } else if (!strcmp(word, "name")) {
        if (*description->printer.name || !next_word(description) || !keep_name(description->printer.name, word)) problem = "Invalid printer name";
    } else if (!strcmp(word, "font")) problem = read_font(description);
    else if (!strcmp(word, "use")) problem = read_stand_in(description);
    else if (!strcmp(word, "every-letter")) problem = read_every_letter(description);
    else if (!strcmp(word, "shape")) problem = read_shape(description);
    else if (!strcmp(word, "widths")) problem = read_widths(description);
    else problem = "Unknown font description field";
    /* Only a comment may follow. */
    if (!problem && next_word(description) && *word != '#') problem = "Unexpected font description data";
    return problem;
}

/* Reads all lines. */
static const char *read_lines(Description *description) {
    const char *problem = NULL;
    int has_version = 0, font;
    for (step(description); !problem && description->next != END_OF_FILE;) {
        if (next_word(description) && *description->word != '#') problem = read_line(description, &has_version);
        while (description->next != '\n' && description->next != END_OF_FILE) step(description);
        if (description->next == '\n') step(description);
    }
    if (problem) return problem;
    if (!has_version || !*description->printer.name || !description->printer.count) return "Incomplete font description";
    for (font = 0; font < MOST_PRINTER_FONTS; ++font)
        if (description->is_known[font] && !description->has_pitch[font] && !description->has_widths[font]) return "A font needs a pitch or letter widths";
    return NULL;
}

/* Reads a file of the folder. The printer's fonts are to be freed if this returns NULL. */
static const char *read_printer(const char *file, Printer *printer, int loads_widths) {
    Description *description = memory_resize(NULL, sizeof *description);
    char *path = memory_resize(NULL, FOLDER_ROOM + PRINTER_NAME_ROOM);
    const char *problem = no_memory;
    memset(printer, 0, sizeof *printer);
    if (description && path) {
        memset(description, 0, sizeof *description);
        description->loads_widths = loads_widths;
        { int code; for (code = 0; code < 64; ++code) description->printer.stand_ins[code] = (uint8_t)code; }
        strcpy(path, printer_folder);
        strcat(path, file);
        description->file = open(path, O_RDONLY | O_BINARY);
        if (description->file < 0) problem = "This printer font description can't be read.";
        else {
            problem = read_lines(description);
            if (description->is_stopped) problem = "The reading was stopped.";
            description->printer.has_loaded = loads_widths;
            close(description->file);
            if (problem) free_printer(&description->printer);
            else *printer = description->printer;
        }
    }
    memory_free(path);
    memory_free(description);
    return problem;
}

/* ---- The folder ---- */

/* 1 if a file's name ends in ".epf", as DOS writes it or as Linux does. */
static int is_description(const char *name) {
    const size_t length = strlen(name);
    return length > 4 && length < PRINTER_NAME_ROOM && name[length - 4] == '.' && (name[length - 3] | 32) == 'e' &&
           (name[length - 2] | 32) == 'p' && (name[length - 1] | 32) == 'f';
}

/* Takes a file of the folder into its sorted list. */
static int take_file(void *context, const FolderEntry *entry) {
    PrinterList *list = context;
    int place = list->count;
    if (entry->is_folder || !is_description(entry->name)) return 1;
    if (list->count == list->room) {
        const int room = list->room + 8;
        char (*files)[PRINTER_NAME_ROOM] = memory_resize(list->files, (size_t)room * sizeof *files);
        if (!files) return 0;
        list->files = files;
        list->room = room;
    }
    while (place && strcmp(list->files[place - 1], entry->name) > 0) --place;
    memmove(list->files + place + 1, list->files + place, (size_t)(list->count - place) * sizeof *list->files);
    strcpy(list->files[place], entry->name);
    ++list->count;
    return 1;
}

const char *printer_list(PrinterList *list) {
    int number;
    memset(list, 0, sizeof *list);
    if (printer_folder) folder_read(printer_folder, take_file, list);
    if (!list->count) return "No printer font descriptions found";
    list->names = memory_resize(NULL, (size_t)list->count * sizeof *list->names);
    if (!list->names) return no_memory;
    for (number = 0; number < list->count; ++number) {
        Printer printer;
        const char *problem = read_printer(list->files[number], &printer, 0);
        if (problem) return problem;
        strcpy(list->names[number], printer.name);
        free_printer(&printer);
    }
    return NULL;
}

void printer_list_free(PrinterList *list) {
    memory_free(list->files);
    memory_free(list->names);
    memset(list, 0, sizeof *list);
}

const char *printer_choose(const char *file) {
    Printer printer;
    const char *problem = read_printer(file, &printer, 0);
    if (problem) return problem;
    free_printer(&chosen);
    chosen = printer;
    strcpy(chosen_file, file);
    return NULL;
}

/* Finds the folder: beside the program, or else in the current one. */
static void find_folder(const char *program) {
    static const char name[] = "printers";
    size_t length = strlen(program);
    char *path = memory_resize(NULL, FOLDER_ROOM);
    if (!path) return;
    while (length && program[length - 1] != '/' && program[length - 1] != '\\' && program[length - 1] != ':') --length;
    if (length + sizeof name + 1 > FOLDER_ROOM) length = 0;
    memcpy(path, program, length);
    strcpy(path + length, name);
    if (!folder_exists(path)) strcpy(path, name);
    if (!folder_exists(path)) { memory_free(path); return; }
#ifdef __WATCOMC__
    strcat(path, "\\");
#else
    strcat(path, "/");
#endif
    printer_folder = path;
}

/* Takes the printer with this name. A damaged description of another one must not get in the way. */
static int choose_by_name(const char *name) {
    PrinterList list;
    int number, found = 0;
    memset(&list, 0, sizeof list);
    folder_read(printer_folder, take_file, &list);
    for (number = 0; number < list.count && !found; ++number) {
        Printer printer;
        if (read_printer(list.files[number], &printer, 0)) continue;
        found = !strcmp(printer.name, name);
        if (found) { free_printer(&chosen); chosen = printer; strcpy(chosen_file, list.files[number]); } else free_printer(&printer);
    }
    printer_list_free(&list);
    return found;
}

const char *printer_begin(const char *program) {
    char name[PRINTER_NAME_ROOM];
    const char *problem = NULL;
    PrinterList list;
    int number;
    find_folder(program);
    if (printer_folder) {
        memset(&list, 0, sizeof list);
        folder_read(printer_folder, take_file, &list);
        for (number = 0; number < list.count; ++number)
            if (!strcmp(list.files[number], "tty.epf") || !strcmp(list.files[number], "TTY.EPF")) problem = printer_choose(list.files[number]);
        printer_list_free(&list);
    }
    if (!settings_read("printer", name, sizeof name) || !*name || !strcmp(name, printer_name())) return problem;
    if (printer_folder && choose_by_name(name)) return problem;
    strcpy(start_message, "Printer ");
    strcat(start_message, name);
    strcat(start_message, " isn't in the printers folder; using ");
    strcat(start_message, printer_name());
    return start_message;
}

void printer_end(void) {
    free_printer(&chosen);
    memory_free(printer_folder);
    memset(&chosen, 0, sizeof chosen);
    printer_folder = NULL;
}

/* ---- What it has ---- */

const char *printer_name(void) { return chosen.count ? chosen.name : "TTY"; }

const char *printer_file(void) { return chosen_file; }

void printer_font_folder(char *path, size_t room) {
    size_t length = printer_folder ? strlen(printer_folder) : 0;
    if (length) --length; /* The separator at its end. */
    while (length && printer_folder[length - 1] != '/' && printer_folder[length - 1] != '\\' && printer_folder[length - 1] != ':') --length;
    if (length + 6 > room) length = 0;
    if (length) memcpy(path, printer_folder, length);
    strcpy(path + length, "fonts");
}

int printer_font_count(void) { return chosen.count ? chosen.count : 1; }

int printer_font(int place, const char **name) {
    *name = chosen.count ? chosen.fonts[place].name : "Fixed 10 cpi";
    return chosen.count ? chosen.fonts[place].number : 0;
}

/* Fonts this printer hasn't got are printed in their stand-in. */
int printer_font_shape(int number) {
    const PrinterFont *font = font_number(&chosen, number);
    if (!font && chosen.count && number >= 0 && number < 64) font = font_number(&chosen, chosen.stand_ins[number]);
    return font ? font->shape : SHAPE_MONO;
}

const char *printer_font_name(int number) {
    const char *name;
    int place;
    for (place = 0; place < printer_font_count(); ++place) if (printer_font(place, &name) == number) return name;
    return NULL;
}

/* Reports whether this printer changes the usual screen measurement. */
int printer_is_measured(void) { return chosen.measured; }

/* Loads widths only for the time that printed breaks need them. */
const char *printer_breaks(int enabled) {
    Printer printer;
    const char *problem;
    int font, style;
    forget_ready_widths();
    keep_widths = enabled && chosen.measured;
    if (!keep_widths) {
        for (font = 0; font < chosen.count; ++font)
            for (style = 0; style < 4; ++style) {
                memory_free(chosen.fonts[font].widths[style]);
                chosen.fonts[font].widths[style] = NULL;
            }
        chosen.has_loaded = 0;
        return NULL;
    }
    if (chosen.has_loaded) return NULL;
    problem = read_printer(chosen_file, &printer, 1);
    if (problem) { printer_breaks(0); return problem; }
    free_printer(&chosen);
    chosen = printer;
    return NULL;
}

int printer_load_widths(int (*must_stop)(void)) {
    Printer printer;
    const char *problem;
    if (!chosen.measured || chosen.has_loaded) return 1;
    stop_reading = must_stop;
    problem = read_printer(chosen_file, &printer, 1);
    stop_reading = NULL;
    if (problem) return 0;
    free_printer(&chosen);
    chosen = printer;
    return 1;
}

void printer_use_widths(int is_used) { keep_widths = is_used && chosen.has_loaded; }

/* Whether the shared breaker can use the loaded printer widths. */
int printer_breaks_active(void) { return keep_widths && chosen.measured; }

/* Returns a font's common letter width, or zero when its letters have different widths. */
int printer_fixed_width(int number, int half_points) {
    PrinterFont *font;
    int width;
    if (!chosen.count) return 144;
    font = font_number(&chosen, number >= 0 && number < 64 ? chosen.stand_ins[number] : 0);
    if (!font) font = chosen.fonts;
    if (!font->every) {
        if (!font->widths[0] || !font->widths[0][32]) return 1440 / (font->pitch ? font->pitch : 1);
        return 0;
    }
    width = (int)(((int32_t)font->every * half_points + 50) / 100);
    return width > 0 ? width : 1;
}

/* Measures one Unicode letter with the same style and fallback rules. */
int printer_letter_width(int number, int bold, int italic, int half_points, uint32_t letter) {
    PrinterFont *font;
    const uint16_t *widths;
    int width, index;
    if (!chosen.count) return 144;
    font = font_number(&chosen, number >= 0 && number < 64 ? chosen.stand_ins[number] : 0);
    if (!font) font = chosen.fonts;
    widths = font->widths[0];
    if (!font->every && (!widths || !widths[32])) return 1440 / (font->pitch ? font->pitch : 1);
    width = font->every;
    if (!width) {
        const uint16_t *own = font->widths[(bold ? 1 : 0) + (italic ? 2 : 0)];
        if (own && own[32]) widths = own;
        index = letter < 256 ? (int)letter : width_index(letter);
        width = index >= 0 && index < 352 ? widths[index] : 0;
        if (!width) width = widths[48] ? widths[48] : 600;
    }
    width = (int)(((int32_t)width * half_points + 50) / 100);
    return width > 0 ? width : 1;
}

/* Returns rounded ASCII widths for one look, or NULL when memory is unavailable. */
const uint16_t *printer_ready_widths(int font, int size, int bold, int italic, int capitals, int small_capitals) {
    unsigned slot, letter;
    int flags = bold + 2 * italic + 4 * capitals + 8 * small_capitals;
    ReadyWidths *ready;
    if (!ready_widths) {
        ready_widths = memory_resize(NULL, 8 * sizeof *ready_widths);
        if (!ready_widths) return NULL;
        memset(ready_widths, 0, 8 * sizeof *ready_widths);
    }
    ready = &ready_widths[last_widths];
    if (ready->valid && ready->font == font && ready->size == size && ready->flags == flags) return ready->widths;
    for (slot = 0; slot < 8; ++slot) {
        ready = &ready_widths[slot];
        if (ready->valid && ready->font == font && ready->size == size && ready->flags == flags) { last_widths = slot; return ready->widths; }
    }
    last_widths = next_widths;
    ready = &ready_widths[next_widths];
    next_widths = (next_widths + 1) % 8;
    ready->font = font; ready->size = size; ready->flags = flags;
    for (letter = 32; letter <= 126; ++letter) {
        int printed = letter, points = size;
        if ((capitals || small_capitals) && letter >= 'a' && letter <= 'z') {
            printed -= 'a' - 'A';
            if (small_capitals) points = size * 4 / 5 > 0 ? size * 4 / 5 : 1;
        }
        ready->widths[letter - 32] = (uint16_t)printer_letter_width(font, bold, italic, points, printed);
    }
    ready->valid = 1;
    return ready->widths;
}
