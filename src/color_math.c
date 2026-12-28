/* Color arithmetic runs only when a scheme or a saved choice changes. */
#include "color_model.h"
#include "memory.h"
#include <string.h>
#include <stdlib.h>

/* Colors are stored as numbers: below 38 one with a name, and from there on a place in the scheme's part of scheme_colors. */
typedef struct {
    const char *name, *group;
    uint8_t monochrome;
    uint16_t first;              /* In scheme_colors. */
    uint8_t foregrounds[COLOR_PARTS], backgrounds[PART_AUTO_BREAK]; /* Later parts have the text's background. */
    uint8_t shadows[2], screen[16];
} Scheme;
#include "color_schemes.inc"
/* What the furniture's colors are made from. */
enum { BASE_INK, BASE_ACCENT, BASE_WARM };
static const uint32_t scheme_bases[COLOR_SCHEMES][3] = {
    {0xdadadaUL,0x005fafUL,0xaf8700UL}, {0xffffffUL,0x000000UL,0xaa5500UL}, {0xaaaaaaUL,0x0000aaUL,0xaa5500UL},
    {0xc6c6c6UL,0x000000UL,0x444444UL}, {0xffb000UL,0xffb000UL,0xffc040UL}, {0x33ff66UL,0x33ff66UL,0x80ff9cUL},
    {0xf8f8f2UL,0xbd93f9UL,0xffb86cUL}, {0xd8dee9UL,0x88c0d0UL,0xd08770UL}, {0xc0caf5UL,0x7aa2f7UL,0xe0af68UL},
    {0xcdd6f4UL,0xcba6f7UL,0xfab387UL}, {0xebdbb2UL,0xfabd2fUL,0xb8bb26UL}, {0xabb2bfUL,0x61afefUL,0xd19a66UL},
    {0x93a1a1UL,0x268bd2UL,0x859900UL}, {0x586e75UL,0x268bd2UL,0xb58900UL}, {0x1c1c1cUL,0x303030UL,0x8a6d1dUL},
    {0x1d1c1dUL,0x1264a3UL,0xd99a1cUL}, {0xdbdee1UL,0x5865f2UL,0x23a55aUL}, {0xdde3e8UL,0xff4500UL,0xffb000UL},
    {0xe7e9eaUL,0x1d9bf0UL,0x00ba7cUL}, {0x1c1e21UL,0x1877f2UL,0xf0a020UL}, {0xe6e6e6UL,0x1ed760UL,0xf59b23UL},
    {0xe6edf3UL,0x2f81f7UL,0xd29922UL}, {0x37352fUL,0x4a6f8aUL,0xa88a4aUL},
};

static const uint32_t linear_light[256] = {
    0,304,607,911,1214,1518,1821,2125,2428,2732,3035,3347,3677,4025,4391,4777,
    5182,5605,6049,6512,6995,7499,8023,8568,9134,9721,10330,10960,11612,12286,12983,13702,
    14444,15209,15996,16807,17642,18500,19382,20289,21219,22174,23153,24158,25187,26241,27321,28426,
    29557,30713,31896,33105,34340,35601,36889,38204,39546,40915,42311,43735,45186,46665,48172,49707,
    51269,52861,54480,56128,57805,59511,61246,63010,64803,66626,68478,70360,72272,74214,76185,78187,
    80220,82283,84376,86500,88656,90842,93059,95307,97587,99899,102242,104616,107023,109462,111932,114435,
    116971,119538,122139,124772,127438,130136,132868,135633,138432,141263,144128,147027,149960,152926,155926,158961,
    162029,165132,168269,171441,174647,177888,181164,184475,187821,191202,194618,198069,201556,205079,208637,212231,
    215861,219526,223228,226966,230740,234551,238398,242281,246201,250158,254152,258183,262251,266356,270498,274677,
    278894,283149,287441,291771,296138,300544,304987,309469,313989,318547,323143,327778,332452,337164,341914,346704,
    351533,356400,361307,366253,371238,376262,381326,386429,391572,396755,401978,407240,412543,417885,423268,428690,
    434154,439657,445201,450786,456411,462077,467784,473531,479320,485150,491021,496933,502886,508881,514918,520996,
    527115,533276,539479,545724,552011,558340,564712,571125,577580,584078,590619,597202,603827,610496,617207,623960,
    630757,637597,644480,651406,658375,665387,672443,679542,686685,693872,701102,708376,715694,723055,730461,737910,
    745404,752942,760525,768151,775822,783538,791298,799103,806952,814847,822786,830770,838799,846873,854993,863157,
    871367,879622,887923,896269,904661,913099,921582,930111,938686,947307,955973,964686,973445,982251,991102,1000000,
};

/* The fixed sixteen-color slots follow the C++ enum, rather than PC attribute order. */
static const uint32_t standard_rgb[16] = {
    0x000000UL,0xaa0000UL,0x00aa00UL,0xaa5500UL,0x0000aaUL,0xaa00aaUL,0x00aaaaUL,0xaaaaaaUL,
    0x555555UL,0xff5555UL,0x55ff55UL,0xffff55UL,0x5555ffUL,0xff55ffUL,0x55ffffUL,0xffffffUL
};
static const uint8_t shade_slots[21][3] = {
    {18,4,4},{253,7,7},{231,15,7},{252,7,7},{16,0,0},{160,1,1},
    {231,15,7},{243,8,0},{61,5,5},{24,4,4},{30,6,6},{255,15,7},
    {25,4,4},{233,0,0},{240,8,7},{247,7,7},{250,7,7},{236,8,0},{74,6,6},{159,14,6},{229,11,3}
};
static const char *const color_names[] = {
    "black","red","green","yellow","blue","magenta","cyan","white",
    "dark grey","bright red","bright green","bright yellow","bright blue","bright magenta","bright cyan","bright white",
    "same as document text","page blue","page ink","paper white","bar grey","ink black","hot red","edge light","edge dark",
    "ribbon blue","ruler blue","title teal","field white","accent blue","shadow back","shadow ink","button grey","control grey",
    "track grey","ruler tick","ruler number","italic ink"
};
static const char *const part_names[] = {
    "text","frame","ribbon","ruler","menu","menu_highlight","menu_letter","status","message","dialog","field",
    "dialog_highlight","highlighted_letter","auto_break","user_break","section_break","italic","double_underline",
    "strike","capitals_baseline","hidden","combination","bold","underline"
};
static const char *const part_labels[] = {
    "Document text","Window frame","Ribbon","Ruler","Menu bar","Menu highlight","Menu letter","Status bar","Message bar",
    "Dialog boxes","Dialog fields","Dialog highlight","Highlighted letter","Automatic page break","User page break","Section break",
    "Italic","Double underline","Strikethrough","Small caps, raised/lowered","Hidden","Combinations","Bold","Underline"
};
static const uint8_t part_uses[] = {
    COLOR_PAGE,COLOR_FRAME,COLOR_RIBBON,COLOR_RULER,COLOR_MENU,COLOR_MENU_CHOSEN,COLOR_MENU_LETTER,COLOR_STATUS,COLOR_MESSAGE,
    COLOR_BOX,COLOR_FIELD,COLOR_BOX_CHOSEN,COLOR_MENU_CHOSEN_LETTER,COLOR_RULE,COLOR_PAGE_BREAK,COLOR_SECTION_BREAK,
    COLOR_ITALIC,COLOR_DOUBLE_UNDERLINE,COLOR_STRIKE,COLOR_RAISED_OR_SMALL,COLOR_HIDDEN,COLOR_COMBINED,COLOR_BOLD,COLOR_UNDERLINE
};

/* Return scheme metadata only to callers in this same loaded group. */
const char *color_scheme_name(int scheme) { return schemes[scheme].name; }
/* Keep picker headings with their schemes. */
const char *color_scheme_group(int scheme) { return schemes[scheme].group; }
/* Use stable INI suffixes shared with the reference. */
const char *color_part_name(int part) { return part_names[part]; }
/* Keep dialog labels distinct from saved names. */
const char *color_part_label(int part) { return part_labels[part]; }
/* Resolve the editor's semantic use once while installing a palette. */
int color_part_use(int part) { return part_uses[part]; }

/* The color that a stored number of a scheme means. */
static ColorValue scheme_value(int scheme, unsigned number) {
    const uint8_t *rgb;
    if (number < 38) return number;
    rgb = scheme_colors[schemes[scheme].first + number - 38];
    return 0x1000000UL | (uint32_t)rgb[0] << 16 | (unsigned)rgb[1] << 8 | rgb[2];
}

/* Copies a scheme, so that its table needn't stay in memory. */
void color_scheme(Palette *palette, int scheme) {
    int part;
    for (part = 0; part < COLOR_PARTS; ++part) {
        palette->parts[part].foreground = scheme_value(scheme, schemes[scheme].foregrounds[part]);
        palette->parts[part].background = scheme_value(scheme, schemes[scheme].backgrounds[part < PART_AUTO_BREAK ? part : 0]);
    }
    palette->scheme = (uint8_t)scheme;
    palette->monochrome = (uint8_t)schemes[scheme].monochrome;
    palette->scheme_selected = 0;
}

/* A stable exact spelling uses caller storage, avoiding a resident temporary. */
const char *color_name(ColorValue color, char *text) {
    static const char digits[] = "0123456789abcdef";
    int place;
    if (color < 38) return color_names[(unsigned)color];
    strcpy(text,"rgb:");
    for (place = 0; place < 6; ++place) text[4 + place] = digits[(unsigned)(color >> (20 - 4 * place)) & 15];
    text[10] = 0;
    return text;
}

/* Read named or packed colors without changing an invalid choice. */
ColorValue color_parse(const char *text, ColorValue fallback) {
    static const char digits[] = "0123456789abcdef";
    unsigned number;
    ColorValue packed = 0;
    for (number = 0; number < 38; ++number) if (!strcmp(text, color_names[number])) return number;
    if (strlen(text) != 10 || strncmp(text,"rgb:",4)) return fallback;
    for (number = 4; number < 10; ++number) {
        const char *digit = strchr(digits, text[number]);
        if (!digit) return fallback;
        packed = packed * 16 + (unsigned)(digit - digits);
    }
    return 0x1000000UL + packed;
}

/* Construct a fixed xterm color, including its independent ANSI entries. */
ColorValue color_terminal(int entry) {
    static const uint32_t ansi[16] = {0,0x800000UL,0x008000UL,0x808000UL,0x000080UL,0x800080UL,0x008080UL,0xc0c0c0UL,
        0x808080UL,0xff0000UL,0x00ff00UL,0xffff00UL,0x0000ffUL,0xff00ffUL,0x00ffffUL,0xffffffUL};
    static const unsigned levels[] = {0,95,135,175,215,255};
    uint32_t red, green, blue;
    if (entry < 16) return 0x1000000UL + ansi[entry];
    if (entry >= 232) red = green = blue = (unsigned)(8 + 10 * (entry - 232));
    else {
        entry -= 16;
        red = levels[entry / 36];
        green = levels[entry / 6 % 6];
        blue = levels[entry % 6];
    }
    return 0x1000000UL + (red << 16) + (green << 8) + blue;
}

/* Resolve historic names before exact color arithmetic. */
ColorValue color_exact(ColorValue color) {
    if (color >= 0x1000000UL) return color;
    return color_terminal(color > 16 ? shade_slots[(unsigned)color - 17][0] : (int)color);
}

/* Compare squared RGB distances with 32-bit products on 16-bit DOS. */
static uint32_t distance(ColorValue first, ColorValue second) {
    uint32_t result = 0;
    int shift;
    for (shift = 0; shift <= 16; shift += 8) {
        const int32_t delta = (int32_t)(first >> shift & 255) - (int32_t)(second >> shift & 255);
        result += (uint32_t)(delta * delta);
    }
    return result;
}

/* Use the reference's integer linear-light table and weights. */
static uint32_t light(ColorValue color) {
    uint32_t red, green, blue;
    color = color_exact(color);
    red = linear_light[(unsigned)(color >> 16 & 255)];
    green = linear_light[(unsigned)(color >> 8 & 255)];
    blue = linear_light[(unsigned)(color & 255)];
    /* Separate whole shares before multiplying: the remainder sum fits 32 bits. */
    return red/10000*2126 + green/10000*7152 + blue/10000*722 +
        (red%10000*2126 + green%10000*7152 + blue%10000*722)/10000;
}

/* Contrast is in hundredths; no floating point or screen calls occur here. */
int color_contrast(ColorValue first, ColorValue second) {
    const uint32_t one = light(first) + 50000UL, other = light(second) + 50000UL;
    return (int)(one > other ? one * 100 / other : other * 100 / one);
}

/* Resolve inheritance without changing the saved choices. */
PartColor color_effective(const Palette *palette, int part) {
    PartColor pair = palette->parts[part];
    if (pair.foreground == COLOR_INHERIT) pair.foreground = palette->parts[0].foreground;
    if (part >= PART_AUTO_BREAK) pair.background = palette->parts[0].background;
    return pair;
}

/* Exact collisions disable OK before any screen reduction. */
int color_invisible(const Palette *palette) {
    int part;
    for (part = 0; part < COLOR_PARTS; ++part) {
        const PartColor pair = color_effective(palette, part);
        if (pair.foreground == pair.background) return part;
    }
    return -1;
}

/* The reference exempts yellow on blue and warns about green on blue. */
static unsigned fixed_number(ColorValue color);
int color_hard_to_read(PartColor pair) {
    if ((pair.foreground == 2 && pair.background == 4) || (pair.foreground == 4 && pair.background == 2)) return 1;
    if ((pair.foreground == 3 && pair.background == 4) || (pair.foreground == 4 && pair.background == 3)) return 0;
    pair.foreground = 0x1000000UL + standard_rgb[fixed_number(pair.foreground)];
    pair.background = 0x1000000UL + standard_rgb[fixed_number(pair.background)];
    return color_contrast(pair.foreground, pair.background) < 300;
}

/* Recognise unchanged schemes independently of their reset baseline. */
int color_matches(const Palette *palette) {
    int scheme, part;
    for (scheme = 0; scheme < COLOR_SCHEMES; ++scheme) {
        int matches = palette->monochrome == schemes[scheme].monochrome;
        Palette baseline;
        color_scheme(&baseline,scheme);
        for (part = 0; part < COLOR_PARTS && matches; ++part) {
            const PartColor current = color_effective(palette,part), original = color_effective(&baseline,part);
            matches = palette->parts[part].foreground == baseline.parts[part].foreground &&
                current.foreground == original.foreground && current.background == original.background;
        }
        if (matches) return scheme;
    }
    return -1;
}

/* Match a pair to sixteen exact colors, preserving the reference's contrast threshold. */
uint8_t color_numbers(const ColorValue screen[16], PartColor pair) {
    unsigned surface = 0, number, ink = 0, clearest = 0;
    uint32_t nearest = 0xffffffffUL;
    int reached, best_contrast = -1, needed;
    const ColorValue foreground = color_exact(pair.foreground), background = color_exact(pair.background);
    int standard = pair.foreground < 16 && pair.background < 16 && pair.foreground != pair.background;
    for (number = 0; number < 16 && standard; ++number) standard = screen[number] == 0x1000000UL + standard_rgb[number];
    if (standard) return (uint8_t)(pair.foreground | pair.background << 4);
    for (number = 1; number < 16; ++number)
        if (distance(screen[number], background) < distance(screen[surface], background)) surface = number;
    needed = color_contrast(foreground, background);
    if (needed > 450) needed = 450;
    for (number = 0; number < 16; ++number) {
        reached = color_contrast(screen[number], screen[surface]);
        if (reached > best_contrast) { best_contrast = reached; clearest = number; }
        if (reached >= needed && distance(screen[number], foreground) < nearest) {
            nearest = distance(screen[number], foreground); ink = number;
        }
    }
    return (uint8_t)((nearest == 0xffffffffUL ? clearest : ink) | surface << 4);
}

/* Round mixed channels to even at ties, as the reference does. */
static ColorValue blend(ColorValue first, ColorValue second, int share) {
    ColorValue result = 0x1000000UL;
    int shift;
    first = color_exact(first); second = color_exact(second);
    for (shift = 0; shift <= 16; shift += 8) {
        const uint32_t sum = (first >> shift & 255) * (unsigned)(100 - share) + (second >> shift & 255) * (unsigned)share;
        uint32_t lower = sum / 100, rest = sum % 100;
        if (rest > 50 || (rest == 50 && lower % 2)) ++lower;
        result |= lower << shift;
    }
    return result;
}

/* Move toward black or white in twenty steps until the ink is readable. */
static ColorValue readable(ColorValue ink, ColorValue back, int least) {
    const ColorValue goal = light(back) < 179129UL ? 0x1ffffffUL : 0x1000000UL;
    int step;
    for (step = 0; step <= 100; step += 5) {
        const ColorValue tried = blend(ink, goal, step);
        if (color_contrast(tried, back) >= least) return tried;
    }
    return goal;
}

/* Derive furniture from the current panel, keeping Platen's approved shades. */
static void furniture(const Palette *palette, PartColor used[33]) {
    /* Platen's own, by name. */
    static const uint8_t platen_shades[6] = {23, 24, 31, 30, 21, 32};
    static const uint8_t platen_tints[5][2] = {{31, 28}, {3, 28}, {29, 28}, {29, 20}, {24, 20}};
    const PartColor panel = color_effective(palette, PART_DIALOG), field = color_effective(palette, PART_FIELD);
    const PartColor menu = color_effective(palette, PART_MENU);
    ColorValue shades[6];
    int number;
    for (number = 0; number < 6; ++number) shades[number] = platen_shades[number];
    if (palette->scheme) {
        shades[2] = scheme_value(palette->scheme, schemes[palette->scheme].shadows[0]);
        shades[3] = scheme_value(palette->scheme, schemes[palette->scheme].shadows[1]);
        shades[0] = blend(panel.background,0x1ffffffUL,light(panel.background) < 200000UL ? 18 : 80);
        shades[1] = blend(panel.background,0x1000000UL,50);
        ColorValue ink;
        const ColorValue page_text = 0x1000000UL + scheme_bases[palette->scheme][BASE_INK];
        shades[5] = blend(panel.background,panel.foreground,22);
        ink = color_contrast(page_text,shades[5]) >= 450 ? page_text : shades[5];
        shades[4] = light(shades[5]) > 100000UL && light(shades[5]) < 500000UL && color_contrast(0x1ffffffUL,shades[5]) >= 360 ?
            0x1ffffffUL : readable(ink,shades[5],900);
    }
    used[24].foreground = shades[0]; used[24].background = panel.background;
    used[25].foreground = shades[1]; used[25].background = panel.background;
    used[26].foreground = shades[2]; used[26].background = shades[3];
    used[27].foreground = shades[4]; used[27].background = shades[5];
    for (number = 0; number < 5; ++number) {
        used[28 + number].foreground = platen_tints[number][0];
        used[28 + number].background = platen_tints[number][1];
    }
    used[28].background = used[29].background = used[30].background = field.background;
    used[31].background = panel.background; used[32].background = menu.background;
    if (palette->scheme) {
        used[28].foreground = readable(blend(field.foreground,field.background,40),field.background,450);
        used[29].foreground = readable(0x1000000UL+scheme_bases[palette->scheme][BASE_WARM],field.background,300);
        used[30].foreground = readable(0x1000000UL+scheme_bases[palette->scheme][BASE_ACCENT],field.background,450);
        used[31].foreground = readable(0x1000000UL+scheme_bases[palette->scheme][BASE_ACCENT],panel.background,450);
        used[32].foreground = readable(blend(menu.foreground,menu.background,40),menu.background,450);
    }
}

enum { USED = 33, CANDIDATES = USED * 2 };
/* A color that the screen would like: how much it is used, and whether another one took its place. */
typedef struct { ColorValue color; uint32_t weight; uint8_t merged; } Candidate;
/* A number of 64 bits. */
typedef struct { uint32_t high, low; } Cost;
/* Choosing sixteen colors out of all that are wanted. The numbers in the tables are those of the candidates. */
typedef struct {
    Candidate candidates[CANDIDATES];
    uint8_t together[USED][2];                 /* The text and background of each part of the screen. */
    uint8_t surfaces[5];                       /* The large areas, which must stay different. */
    uint8_t apart[CANDIDATES][CANDIDATES];     /* 1 for two that should not become one. */
    uint32_t distances[CANDIDATES][CANDIDATES]; /* How different two look. */
    unsigned count;                            /* Of the candidates. */
} MergeWork;

/* Compare weighted distances exactly without pulling a 64-bit DOS runtime into memory. */
static Cost weighted_cost(uint32_t distance_value, uint32_t weight) {
    const uint32_t bottom = (distance_value & 65535UL) * (weight & 65535UL);
    const uint32_t first = (distance_value >> 16) * (weight & 65535UL);
    const uint32_t second = (distance_value & 65535UL) * (weight >> 16);
    const uint32_t middle = (bottom >> 16) + (first & 65535UL) + (second & 65535UL);
    Cost cost;
    cost.low = (middle << 16) | (bottom & 65535UL);
    cost.high = (distance_value >> 16) * (weight >> 16) + (first >> 16) + (second >> 16) + (middle >> 16);
    return cost;
}

/* Add each exact color once, preserving insertion order at ties. */
static unsigned place_of(MergeWork *work, ColorValue color, uint32_t weight) {
    unsigned place;
    for (place = 0; place < work->count; ++place) if (work->candidates[place].color == color) break;
    if (place == work->count) { work->candidates[place].color = color; ++work->count; }
    work->candidates[place].weight += weight;
    return place;
}

/* Prevent merging text with its own surface, and distinct structural surfaces. */
static void keep_apart(MergeWork *work, unsigned first, unsigned second) {
    if (first != second) work->apart[first][second] = work->apart[second][first] = 1;
}

/* Merge nearest lightly used colors, retaining the more heavily used exact color. */
static void merge_screen(MergeWork *work, const PartColor used[USED], uint32_t weights[USED][2], const ColorValue surfaces[5], ColorValue screen[16]) {
    unsigned first, second, number, remaining, best_first, best_second, stays, goes, round;
    Cost best_cost;
    memset(work, 0, sizeof *work);
    for (number = 0; number < USED; ++number) {
        work->together[number][0] = (uint8_t)place_of(work, used[number].foreground, weights[number][0]);
        work->together[number][1] = (uint8_t)place_of(work, used[number].background, weights[number][1]);
    }
    for (number = 0; number < 5; ++number) work->surfaces[number] = (uint8_t)place_of(work, surfaces[number], 0);
    for (number = 0; number < USED; ++number)
        if (color_contrast(used[number].foreground,used[number].background) >= 150)
            keep_apart(work,work->together[number][0],work->together[number][1]);
    for (first = 0; first < 5; ++first) for (second = 0; second < 5; ++second)
        keep_apart(work,work->surfaces[first],work->surfaces[second]);
    for (first = 0; first < work->count; ++first) for (second = first + 1; second < work->count; ++second)
        work->distances[first][second] = distance(work->candidates[first].color, work->candidates[second].color);
    for (remaining = work->count; remaining > 16; --remaining) {
        best_first = best_second = work->count; best_cost.high = best_cost.low = 0;
        for (round = 0; round < 2 && best_first == work->count; ++round)
            for (first = 0; first < work->count; ++first) {
                if (work->candidates[first].merged) continue;
                for (second = first + 1; second < work->count; ++second) {
                    Cost cost;
                    uint32_t weight = work->candidates[first].weight;
                    if (work->candidates[second].merged || (!round && work->apart[first][second])) continue;
                    if (weight > work->candidates[second].weight) weight = work->candidates[second].weight;
                    cost = weighted_cost(work->distances[first][second],1 + weight);
                    if (best_first == work->count || cost.high < best_cost.high ||
                        (cost.high == best_cost.high && cost.low < best_cost.low)) {
                        best_first = first; best_second = second; best_cost = cost;
                    }
                }
            }
        stays = work->candidates[best_first].weight >= work->candidates[best_second].weight ? best_first : best_second;
        goes = stays == best_first ? best_second : best_first;
        work->candidates[stays].weight += work->candidates[goes].weight;
        work->candidates[goes].merged = 1;
        for (number = 0; number < work->count; ++number) if (work->apart[goes][number]) keep_apart(work,stays,number);
    }
    for (number = 0; number < 16; ++number) screen[number] = 0x1000000UL + standard_rgb[number];
    for (number = first = 0; first < work->count; ++first) if (!work->candidates[first].merged) screen[number++] = work->candidates[first].color;
    for (first = number = 0; number < 16; ++number) if (light(screen[number]) < light(screen[first])) first = number;
    { const ColorValue swap = screen[0]; screen[0] = screen[first]; screen[first] = swap; }
}

/* The sixteen colors of an unchanged scheme. */
static void stored_screen(int scheme, ColorValue screen[16]) {
    int number;
    for (number = 0; number < 16; ++number) screen[number] = scheme_value(scheme, schemes[scheme].screen[number]);
}

/* Choose sixteen colors only when editing a palette; transient work is freed at once. */
void color_screen(const Palette *palette, ColorValue screen[16]) {
    static const uint8_t surface_parts[] = {PART_TEXT,PART_DIALOG,PART_DIALOG_HIGHLIGHT,PART_MENU_HIGHLIGHT,PART_MENU};
    PartColor used[USED];
    uint32_t weights[USED][2];
    ColorValue surfaces[5];
    MergeWork *work;
    unsigned number, first, second, attempt;
    if (color_matches(palette) == palette->scheme) { stored_screen(palette->scheme,screen); return; }
    for (number = 0; number < COLOR_PARTS; ++number) used[number] = color_effective(palette, (int)number);
    furniture(palette, used);
    for (number = 0; number < USED; ++number) {
        used[number].foreground = color_exact(used[number].foreground); used[number].background = color_exact(used[number].background);
        weights[number][0] = number == 0 ? 60 : number < 13 ? 20 : number < 24 ? 16 : 8;
        weights[number][1] = number == 0 ? 100 : number < 13 ? 35 : number == 26 || number == 27 ? 20 : 0;
    }
    for (number = 0; number < 5; ++number) surfaces[number] = used[surface_parts[number]].background;
    work = memory_resize(NULL, sizeof *work);
    if (!work) { stored_screen(palette->scheme,screen); return; }
    merge_screen(work,used,weights,surfaces,screen);
    for (attempt = 1; attempt < 8; ++attempt) {
        int fine = 1;
        for (number = 0; number < USED; ++number) {
            const uint8_t pair = color_numbers(screen,used[number]);
            int needed = color_contrast(used[number].foreground,used[number].background);
            if (needed > 450) needed = 450;
            if (color_contrast(screen[pair & 15],screen[pair >> 4]) >= needed) continue;
            weights[number][0] = weights[number][0] * 6 + 1; weights[number][1] = weights[number][1] * 6 + 1; fine = 0;
        }
        for (first = 0; first < 5; ++first) for (second = 0; second < 5; ++second) {
            PartColor one, other;
            one.foreground = one.background = surfaces[first]; other.foreground = other.background = surfaces[second];
            if (surfaces[first] == surfaces[second] || (color_numbers(screen,one) >> 4) != (color_numbers(screen,other) >> 4)) continue;
            for (number = 0; number < USED; ++number)
                if (used[number].background == surfaces[first] || used[number].background == surfaces[second]) weights[number][1] = weights[number][1] * 6 + 1;
            fine = 0;
        }
        if (fine) break;
        merge_screen(work,used,weights,surfaces,screen);
    }
    memory_free(work);
}

/* Map exact colors to fixed PC stand-ins for screens whose palette cannot change. */
static unsigned fixed_number(ColorValue color) {
    if (color < 16) return (unsigned)color;
    if (color < 38) return shade_slots[(unsigned)color - 17][1];
    return (color >> 16 & 255) > 127 ? (1u | (((color >> 8 & 255) > 127) ? 2u : 0u) | ((color & 255) > 127 ? 4u : 0u)) :
        (((color >> 8 & 255) > 127) ? 2u : 0u) | ((color & 255) > 127 ? 4u : 0u);
}

/* Convert the C++ red-first numbers to PC blue-first attribute nibbles. */
static uint8_t pc_pair(unsigned foreground, unsigned background) {
    static const uint8_t order[16] = {0,4,2,6,1,5,3,7,8,12,10,14,9,13,11,15};
    if (foreground == background) foreground = background == 7 ? 0 : 7;
    return (uint8_t)(order[foreground] | order[background] << 4);
}

#define PAIR(letter, background) ((letter) | (background) << 4)
static const uint8_t default_rgb[16][3] = {
    {0x00, 0x00, 0x00}, {0xFF, 0xFF, 0xFF}, {0x00, 0x87, 0x87}, {0x5F, 0x5F, 0xAF},
    {0x5F, 0xAF, 0xD7}, {0x00, 0x00, 0x87}, {0xD0, 0xD0, 0xD0}, {0x00, 0x5F, 0xAF},
    {0xD7, 0x00, 0x00}, {0xFF, 0xFF, 0x00}, {0x80, 0x80, 0x00}, {0x00, 0xFF, 0x00},
    {0xFF, 0xFF, 0xAF}, {0x80, 0x80, 0x80}, {0xFF, 0x00, 0xFF}, {0xFF, 0xD7, 0x5F}
};

/* In the order of the COLOR_ names: with the wanted colors, and with a PC's own. */
static const uint8_t default_pairs[2][COLOR_USES] = {
    {PAIR(7, 1), PAIR(15, 3), PAIR(7, 5), PAIR(3, 1), PAIR(0, 7), PAIR(15, 1), PAIR(8, 7), PAIR(4, 7),
     PAIR(14, 1), PAIR(0, 7), PAIR(15, 3), PAIR(0, 7), PAIR(15, 1), PAIR(4, 7), PAIR(14, 1),
     PAIR(0, 15), PAIR(0, 7), PAIR(7, 4), PAIR(7, 0), PAIR(0, 7), PAIR(0, 7),
     PAIR(8, 15), PAIR(1, 15), PAIR(1, 15), PAIR(1, 7),
     PAIR(3, 1), PAIR(6, 1), PAIR(10, 1), PAIR(3, 1), PAIR(14, 1), PAIR(6, 1), PAIR(10, 1),
     PAIR(12, 1), PAIR(3, 1), PAIR(8, 1), PAIR(13, 1)},
    {PAIR(6, 5), PAIR(1, 2), PAIR(1, 3), PAIR(1, 2), PAIR(0, 6), PAIR(1, 7), PAIR(13, 6), PAIR(8, 6),
     PAIR(9, 7), PAIR(0, 6), PAIR(1, 2), PAIR(0, 6), PAIR(1, 7), PAIR(8, 6), PAIR(9, 7),
     PAIR(0, 1), PAIR(0, 13), PAIR(1, 8), PAIR(13, 0), PAIR(1, 6), PAIR(3, 6),
     PAIR(13, 1), PAIR(10, 1), PAIR(7, 1), PAIR(7, 6),
     PAIR(2, 5), PAIR(10, 5), PAIR(11, 5), PAIR(4, 5), PAIR(12, 5), PAIR(15, 5), PAIR(11, 5),
     PAIR(13, 5), PAIR(2, 5), PAIR(13, 5), PAIR(14, 5)}
};

/* Build plain lookup tables; no arithmetic is added to color_for(). */
void color_apply(const Palette *palette) {
    ColorValue screen[16];
    PartColor used[USED];
    uint8_t rgb[16][3], pairs[2][COLOR_USES];
    int number, part;
    color_attributes = palette->monochrome;
    color_inherited = (uint8_t)((palette->parts[PART_BOLD].foreground == COLOR_INHERIT ? 1 : 0) |
                              (palette->parts[PART_UNDERLINE].foreground == COLOR_INHERIT ? 2 : 0));
    if (palette->scheme == 0 && color_matches(palette) == 0) {
        colors_install(default_rgb, default_pairs);
        return;
    }
    color_screen(palette,screen);
    for (number = 0; number < 16; ++number) {
        rgb[number][0] = (uint8_t)(screen[number] >> 16); rgb[number][1] = (uint8_t)(screen[number] >> 8); rgb[number][2] = (uint8_t)screen[number];
    }
    memset(pairs, 0, sizeof pairs);
    for (part = 0; part < COLOR_PARTS; ++part) used[part] = color_effective(palette,part);
    furniture(palette,used);
    if (!palette->scheme) {
        Palette platen;
        static const uint8_t tint_parts[] = {PART_FIELD,PART_FIELD,PART_FIELD,PART_DIALOG,PART_MENU};
        color_scheme(&platen,0);
        for (number = 0; number < 5; ++number) {
            part = tint_parts[number];
            if (memcmp(&palette->parts[part],&platen.parts[part],sizeof(PartColor))) used[28+number] = used[part];
        }
    }
    for (part = 0; part < COLOR_PARTS; ++part) {
        const int use = part_uses[part];
        pairs[1][use] = color_numbers(screen,used[part]);
        pairs[0][use] = pc_pair(fixed_number(used[part].foreground),fixed_number(used[part].background));
    }
    for (number = 0; number < 9; ++number) {
        static const uint8_t furniture_uses[] = {COLOR_EDGE_LIGHT,COLOR_EDGE_DARK,COLOR_SHADOW,COLOR_BUTTON,
            COLOR_FIELD_SOFT,COLOR_FIELD_ICON,COLOR_FIELD_ACCENT,COLOR_BOX_ACCENT,COLOR_MENU_GRAYED};
        const int use = furniture_uses[number];
        pairs[1][use] = color_numbers(screen,used[24 + number]);
        pairs[0][use] = pc_pair(fixed_number(used[24 + number].foreground),fixed_number(used[24 + number].background));
    }
    for (number = 0; number < 4; ++number) {
        static const uint8_t surfaces[] = {PART_MENU,PART_MENU_HIGHLIGHT,PART_DIALOG,PART_DIALOG_HIGHLIGHT};
        static const uint8_t letter_uses[] = {COLOR_MENU_LETTER,COLOR_MENU_CHOSEN_LETTER,COLOR_BOX_LETTER,COLOR_BOX_CHOSEN_LETTER};
        PartColor letter = used[surfaces[number]], fixed;
        letter.foreground = palette->parts[number%2 ? PART_HIGHLIGHTED_LETTER : PART_MENU_LETTER].foreground;
        if (color_exact(letter.foreground) == color_exact(letter.background)) letter.foreground = used[surfaces[number]].foreground;
        pairs[1][letter_uses[number]] = color_numbers(screen,letter);
        fixed = letter;
        if (fixed_number(fixed.foreground) == fixed_number(fixed.background)) fixed.foreground = used[surfaces[number]].foreground;
        pairs[0][letter_uses[number]] = pc_pair(fixed_number(fixed.foreground),fixed_number(fixed.background));
    }
    { PartColor close; close.foreground = 15; close.background = 1;
      pairs[1][COLOR_CLOSE_MARK] = color_numbers(screen,close); pairs[0][COLOR_CLOSE_MARK] = pc_pair(15,1); }
    colors_install(rgb,pairs);
}
