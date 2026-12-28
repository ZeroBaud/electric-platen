/* Saved palettes use the same names and values as the C++ version. */
#include "color_model.h"
#include "settings.h"
#include <string.h>

/* What was found while reading: any scheme at all, and one with a name we know. */
typedef struct { int seen, known; } SchemeRead;

/* Recognise published names and the four historical aliases. */
static int scheme_number(const char *value) {
    static const char *const old[] = {"platen","blue","black","black_and_white"};
    int scheme;
    for (scheme = 0; scheme < COLOR_SCHEMES; ++scheme)
        if (!strcmp(value,color_scheme_name(scheme)) || (scheme < 4 && !strcmp(value,old[scheme])) ||
            (scheme == 1 && !strcmp(value,"Blue"))) return scheme;
    return -1;
}

/* Like the C++ parser, prefer the last recognised scheme over any future names. */
static void read_scheme(void *context, const char *value) {
    SchemeRead *read = context;
    const int scheme = scheme_number(value);
    read->seen = 1;
    if (scheme >= 0) { color_scheme(&active_palette,scheme); read->known = 1; }
    else if (!read->known) color_scheme(&active_palette,0);
}

/* Saving retains a future name only if the file supplied no recognised scheme. */
static void known_scheme(void *context, const char *value) {
    int *known = context;
    if (scheme_number(value) >= 0) *known = 1;
}

/* Migrate unchanged defaults written by early Blue builds, preserving deliberate edits. */
static int old_blue_default(const Palette *palette) {
    static const uint8_t parts[] = {PART_SECTION_BREAK,PART_DOUBLE_UNDERLINE,PART_COMBINATION,PART_STRIKE,PART_HIDDEN};
    static const uint8_t earlier[] = {2,2,5,1,0};
    Palette updated = *palette, blue;
    unsigned number;
    color_scheme(&blue,1);
    for (number = 0; number < sizeof parts; ++number)
        if (updated.parts[parts[number]].foreground == earlier[number]) updated.parts[parts[number]] = blue.parts[parts[number]];
    return updated.monochrome == blue.monochrome && !memcmp(updated.parts,blue.parts,sizeof blue.parts);
}

/* Copy a loaded string before settings.c can replace this overlay on DOS. */
static void setting_name(char *name, int part) {
    strcpy(name,"color_"); strcat(name,color_part_name(part));
}

/* Read all saved parts against one baseline, then repair invisible combinations. */
void color_load(void) {
    Palette baseline;
    char value[160], name[48];
    int part, wrote_text;
    SchemeRead read = {0,0};
    color_scheme(&active_palette,1);
    settings_values("color_scheme",read_scheme,&read);
    baseline = active_palette;
    wrote_text = settings_read("color_text",value,sizeof value);
    if (settings_read("color_attributes",value,sizeof value)) active_palette.monochrome = !strcmp(value,"on");
    for (part = 0; part < COLOR_PARTS; ++part) {
        char *separator;
        setting_name(name,part);
        if (!settings_read(name,value,sizeof value)) continue;
        separator = strstr(value," on ");
        if (separator) {
            *separator = 0;
            active_palette.parts[part].background = color_parse(separator + 4,baseline.parts[part].background);
        }
        if (part < PART_AUTO_BREAK || !separator || !strncmp(value,"rgb:",4))
            active_palette.parts[part].foreground = color_parse(value,baseline.parts[part].foreground);
    }
    for (part = 0; part < COLOR_PARTS; ++part) {
        PartColor pair;
        if (part >= PART_AUTO_BREAK) active_palette.parts[part].background = active_palette.parts[0].background;
        pair = color_effective(&active_palette,part);
        if (pair.foreground == pair.background) {
            active_palette.parts[part] = baseline.parts[part];
            pair = color_effective(&active_palette,part);
            if (pair.foreground == pair.background) active_palette.parts[part].foreground = active_palette.parts[0].foreground;
        }
    }
    if (!read.seen && (color_matches(&active_palette) == 1 || (wrote_text && old_blue_default(&active_palette)))) color_scheme(&active_palette,0);
    color_apply(&active_palette);
}

/* Write only custom parts; preserving a future scheme does not need resident text. */
int color_save(void) {
    static const char *const old[] = {"platen","blue","black","black_and_white"};
    Palette baseline;
    char value[160], scratch[16], name[48];
    int part, known = 0, fine = 1;
    color_scheme(&baseline,active_palette.scheme);
    if (!active_palette.scheme_selected && active_palette.scheme == 0 && settings_read("color_scheme",value,sizeof value)) {
        settings_values("color_scheme",known_scheme,&known);
    } else known = 1;
    if (known) {
        strcpy(value,active_palette.scheme < 4 ? old[active_palette.scheme] : color_scheme_name(active_palette.scheme));
        if (!settings_write("color_scheme",value)) fine = 0;
    }
    if (active_palette.monochrome == baseline.monochrome) { if (!settings_remove("color_attributes")) fine = 0; }
    else if (!settings_write("color_attributes",active_palette.monochrome ? "on" : "off")) fine = 0;
    for (part = 0; part < COLOR_PARTS; ++part) {
        setting_name(name,part);
        if (!memcmp(&active_palette.parts[part],&baseline.parts[part],sizeof(PartColor))) {
            if (!settings_remove(name)) fine = 0;
            continue;
        }
        strcpy(value,color_name(active_palette.parts[part].foreground,scratch));
        if (part < PART_AUTO_BREAK) {
            strcat(value," on "); strcat(value,color_name(active_palette.parts[part].background,scratch));
        }
        if (!settings_write(name,value)) fine = 0;
    }
    return fine;
}
