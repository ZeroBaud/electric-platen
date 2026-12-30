/* Makes a printer's ready-made description for DOS, beside the one in text: ready_printer FOLDER/NAME.epf.
   It runs on the PC that builds Electric Platen. The file's form is in src/printer.c, which this reads the description with. */
#include "../src/printer.c"
#include <stdio.h>

/* Which printer the user chose doesn't matter here. */
int settings_read(const char *name, char *value, size_t room) { (void)name; (void)value; (void)room; return 0; }

/* Writes a number with its lower byte first. */
static void put_number(FILE *file, unsigned number) { putc(number & 255, file); putc(number >> 8 & 255, file); }

/* Writes a name in the room that ReadyHead and ReadyFont have for it. */
static void put_name(FILE *file, const char *name) {
    int place;
    for (place = 0; place < PRINTER_NAME_ROOM + 1; ++place) putc(*name ? *name++ : 0, file);
}

/* Writes the file. Returns 0 if that fails. */
static int write_ready(const char *path, const Printer *printer, const ReadyHead *sums) {
    FILE *file = fopen(path, "wb");
    unsigned tables = 0;
    int font, style, letter, fine;
    if (!file) return 0;
    for (font = 0; font < printer->count; ++font) for (style = 0; style < 4; ++style) tables += printer->fonts[font].widths[style] != NULL;
    put_number(file, READY_MARK);
    put_number(file, READY_VERSION);
    put_number(file, sums->first_sum);
    put_number(file, sums->second_sum);
    put_number(file, sums->length);
    put_number(file, (unsigned)printer->measured);
    put_number(file, (unsigned)printer->count);
    put_number(file, tables);
    put_name(file, printer->name);
    fwrite(printer->stand_ins, 1, sizeof printer->stand_ins, file);
    for (font = 0; font < printer->count; ++font) {
        put_number(file, printer->fonts[font].number);
        put_number(file, printer->fonts[font].shape);
        put_number(file, printer->fonts[font].pitch);
        put_number(file, printer->fonts[font].every);
        put_name(file, printer->fonts[font].name);
    }
    for (font = 0; font < printer->count; ++font)
        for (style = 0; style < 4; ++style) {
            const uint16_t *widths = printer->fonts[font].widths[style];
            if (!widths) continue;
            put_number(file, printer->fonts[font].number * 4u + (unsigned)style);
            for (letter = 0; letter < WIDTHS_ROOM; ++letter) put_number(file, widths[letter]);
        }
    fine = !ferror(file);
    return !fclose(file) && fine;
}

int main(int count, char **arguments) {
    static char folder[FOLDER_ROOM], path[FOLDER_ROOM];
    const char *name, *problem;
    Printer printer;
    ReadyHead sums;
    if (count != 2 || !*arguments[1] || strlen(arguments[1]) >= sizeof folder) { fputs("ready_printer FOLDER/NAME.epf\n", stderr); return 2; }
    strcpy(path, arguments[1]);
    path[strlen(path) - 1] += 'w' - 'f';
    name = strrchr(arguments[1], '/') ? strrchr(arguments[1], '/') + 1 : arguments[1];
    memcpy(folder, arguments[1], (size_t)(name - arguments[1]));
    folder[name - arguments[1]] = 0;
    printer_folder = folder;
    problem = read_text(name, &printer, 1);
    if (!problem && (!sum_description(name, &sums) || !write_ready(path, &printer, &sums))) problem = "The ready-made description can't be written.";
    if (problem) { fprintf(stderr, "%s: %s\n", arguments[1], problem); remove(path); return 1; }
    free_printer(&printer);
    return 0;
}
