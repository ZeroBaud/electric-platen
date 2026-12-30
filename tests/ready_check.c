/* Checks the ready-made printer descriptions: they say the same as those in text, and one that is damaged or was made from another
 * description isn't used. ready_check FOLDER/NAME.epf, a copy that may be changed. */
#define main make_ready
#include "../tools/ready_printer.c"
#undef main
#include <assert.h>

/* Cuts off a file's last byte, or changes the one before it. */
static void spoil(const char *path, int cuts) {
    static char bytes[40000];
    FILE *file = fopen(path, "rb");
    size_t length;
    assert(file);
    length = fread(bytes, 1, sizeof bytes, file);
    fclose(file);
    assert(length > 1 && length < sizeof bytes);
    file = fopen(path, "wb");
    assert(file);
    if (!cuts) bytes[length - 2] ^= 1;
    fwrite(bytes, 1, length - (cuts ? 1 : 0), file);
    fclose(file);
}

/* Compares two printers, with or without widths. */
static void compare(const Printer *one, const Printer *other) {
    int font, style;
    assert(one->count == other->count && one->measured == other->measured && one->has_loaded == other->has_loaded);
    assert(!strcmp(one->name, other->name) && !memcmp(one->stand_ins, other->stand_ins, sizeof one->stand_ins));
    for (font = 0; font < one->count; ++font) {
        const PrinterFont *left = &one->fonts[font], *right = &other->fonts[font];
        assert(left->number == right->number && left->shape == right->shape && left->pitch == right->pitch && left->every == right->every);
        assert(!strcmp(left->name, right->name));
        for (style = 0; style < 4; ++style) {
            assert(!left->widths[style] == !right->widths[style]);
            if (left->widths[style]) assert(!memcmp(left->widths[style], right->widths[style], WIDTHS_ROOM * sizeof(uint16_t)));
        }
    }
}

int main(int count, char **arguments) {
    static char path[FOLDER_ROOM];
    const char *name;
    Printer text, ready;
    int loads_widths;
    assert(count == 2);
    assert(!make_ready(count, arguments)); /* This also sets the folder. */
    name = strrchr(arguments[1], '/') + 1;
    strcpy(path, arguments[1]);
    path[strlen(path) - 1] = 'w';
    for (loads_widths = 0; loads_widths < 2; ++loads_widths) {
        assert(!read_text(name, &text, loads_widths) && read_ready(name, &ready, loads_widths));
        compare(&text, &ready);
        free_printer(&text);
        free_printer(&ready);
    }
    spoil(path, 1);
    assert(!read_ready(name, &ready, 1) && !ready.fonts && !ready.count);
    assert(!make_ready(count, arguments) && read_ready(name, &ready, 1));
    free_printer(&ready);
    spoil(arguments[1], 0);
    assert(!read_ready(name, &ready, 0) && !read_ready(name, &ready, 1));
    remove(path);
    assert(!read_ready(name, &ready, 0));
    puts("same");
    return 0;
}
