// Turning a colour scheme into what this screen can show: curses pairs, a DOS
// screen's own sixteen colours, tints, shades and shadows.
#include "ui/tui_parts.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

#include "core/utf8.hpp"

namespace ep::ui {

ScreenColors screen_colors = standard_screen_colors();
bool colors_matched = false;
// The scheme in use, which also decides whether formatting shows as plain attributes.
static Palette active_palette = color_scheme(ColorScheme::Platen);

// Colour screens need the base palette; smaller palettes use terminal attributes.
bool usable_colors() { return has_colors() && COLORS >= kBasicColorCount; }

// Sixteen swatches require their own pairs as well as both live and draft palettes.
int shown_color_count() {
    // Monochrome names still permit editing the whole saved palette without allocating pairs.
    if (!usable_colors()) return kColorCount;
    return COLORS >= kColorCount && COLOR_PAIRS >= kSwatchPair + kColorCount ?
        kColorCount : kBasicColorCount;
}

// Curses and DOS order their base colours differently; brightness adds eight in both.
static short terminal_color(Color color) {
    const short colors[] = {COLOR_BLACK, COLOR_RED, COLOR_GREEN, COLOR_YELLOW,
                            COLOR_BLUE, COLOR_MAGENTA, COLOR_CYAN, COLOR_WHITE};
    const int index = static_cast<int>(color);
    if (index >= kColorCount) return static_cast<short>(index);
    return colors[index % kBasicColorCount] + (index >= kBasicColorCount ? kBasicColorCount : 0);
}

// Only DOS gives the whole screen to one program. A Linux terminal's colours belong to its user.
bool may_load_colors() {
#if defined(__DJGPP__)
    return can_change_color() && COLORS == static_cast<int>(kScreenColorCount);
#else
    return false;
#endif
}

#if defined(__DJGPP__)
// The colours DOS was using, as curses levels; they return when the program ends.
static std::array<std::array<short, 3>, kScreenColorCount> dos_colors{};
static bool colors_loaded = false; // The screen shows other colours than those.
#endif
// Put sixteen colours on the screen itself.
void load_colors([[maybe_unused]] const ScreenColors& wanted) {
#if defined(__DJGPP__)
    if (!may_load_colors()) return;
    static bool remembered = false;
    if (!remembered) {
        remembered = true;
        for (short number = 0; number < COLORS; ++number) {
            auto& levels = dos_colors[static_cast<size_t>(number)];
            color_content(number, &levels[0], &levels[1], &levels[2]);
        }
        std::atexit(restore_screen_colors); // Also after an error.
    }
    for (short number = 0; number < COLORS; ++number) {
        // Curses counts each part of a colour from 0 to 1000, RGB from 0 to 255.
        const int value = static_cast<int>(wanted[static_cast<size_t>(number)]);
        const auto level = [&](int shift) { return static_cast<short>((value >> shift & 255) * 1000 / 255); };
        init_color(number, level(16), level(8), level(0));
    }
    colors_loaded = true;
#endif
}

// A change of video mode has put the usual colours back and emptied the screen.
void screen_was_replaced() {
#if defined(__DJGPP__)
    if (colors_loaded) load_colors(screen_colors);
#endif
    clearok(stdscr, TRUE);
}

void restore_screen_colors() {
#if defined(__DJGPP__)
    if (colors_loaded)
        for (short number = 0; number < static_cast<short>(kScreenColorCount); ++number) {
            const auto& levels = dos_colors[static_cast<size_t>(number)];
            init_color(number, levels[0], levels[1], levels[2]);
        }
    colors_loaded = false;
    restore_blinking();
#endif
}

// Decide how a palette reaches this screen, and load its colours where that is possible.
static void prepare_colors(const Palette& palette) {
    colors_matched = false;
    if (COLORS >= 256 || COLORS < static_cast<int>(kScreenColorCount)) return;
    // The three oldest schemes were drawn in standard colours and need no help.
    const bool standard = palette.scheme >= 1 && palette.scheme <= 3;
    const bool own = may_load_colors() && !standard;
    // Elsewhere Platen keeps its hand-picked stand-ins.
    colors_matched = own || palette.scheme > 3;
    if (own) screen_colors = choose_screen_colors(palette);
    else screen_colors = standard_screen_colors();
#if defined(__DJGPP__)
    use_bright_bold(!own);
    if (own) load_colors(screen_colors);
    else if (colors_loaded) {
        restore_screen_colors();
        start_color(); // Brings back bright backgrounds in place of blinking.
    }
#endif
}

// The palette as this screen can show it: 256 fixed shades need rounding first.
Palette shown_palette(const Palette& palette) { return colors_matched ? palette : terminal_palette(palette); }

// Never allocate a pair outside the terminal's advertised table.
void install_pair(short pair, PartColor chosen, bool swatch) {
    if (!usable_colors() || pair >= COLOR_PAIRS) return;
    if (colors_matched) {
        const auto [ink, surface] = screen_color_numbers(screen_colors, chosen);
        init_pair(pair, static_cast<short>(ink), static_cast<short>(surface));
        return;
    }
    if (!swatch) chosen = display_color(chosen, COLORS >= 256 ? 256 : shown_color_count());
    init_pair(pair, terminal_color(chosen.foreground), terminal_color(chosen.background));
}

// Missing pairs use plain attributes on unusually limited terminals.
int pair_attribute(short pair) {
    return usable_colors() && pair < COLOR_PAIRS ? COLOR_PAIR(pair) : A_NORMAL;
}

// Keep the precedence decision shared with the core tests.
Pair formatting_pair(Pair kind, bool bold, bool underline) {
    const auto part = formatting_part(active_palette, kind == TEXT ? ColorPart::Text : ColorPart::Italic,
                                      bold, underline);
    return part == ColorPart::Bold ? FORMAT_BOLD : part == ColorPart::Underline ? FORMAT_UNDERLINE : kind;
}

bool monochrome_theme() { return !usable_colors() || active_palette.monochrome; }

// Which tints suit the current colours: a changed surface uses its plain ink.
static std::array<bool, static_cast<size_t>(Tint::Count)> usable_tints{};

// Derive quieter and accented inks on each scheme's own surfaces.
static void install_tints(const Palette& palette) {
    constexpr ColorPart surfaces[] = {ColorPart::Field, ColorPart::Field, ColorPart::Field, ColorPart::Dialog, ColorPart::Menu};
    const auto platen = color_scheme(ColorScheme::Platen);
    const auto inks = scheme_tints(palette);
    for (size_t index = 0; index < usable_tints.size(); ++index) {
        const auto part = static_cast<size_t>(surfaces[index]);
        const short pair = kTintPair + static_cast<short>(index);
        usable_tints[index] = has_colors() && (COLORS >= 256 || colors_matched) && pair < COLOR_PAIRS && !palette.monochrome &&
                              (palette.scheme != 0 || palette.parts[part] == platen.parts[part]);
        if (usable_tints[index]) install_pair(pair, inks[index]);
    }
}

// The tint's attribute, or the surface's normal one where it can't be used.
int tinted(Tint tint, Pair surface) {
    return usable_tints[static_cast<size_t>(tint)] ? COLOR_PAIR(kTintPair + static_cast<short>(tint)) : attribute(surface);
}

// Which stored border inks have been chosen for the current scheme.
static std::array<bool, 8> border_ready{};
// One screen mapping serves both stored border and shading inks; the file identities never change.
static constexpr Color paragraph_inks[]={Color::Black,Color::Red,Color::Green,Color::Blue,
    Color::Magenta,Color::BrightMagenta,Color::Yellow,Color::White};
// Stable pairs prevent one shaded paragraph from recolouring earlier paragraphs.
static std::map<std::pair<short,short>,short> paragraph_pairs;

// The pair for the black around a page, after those for border inks. COLOR_PAIR holds eight bits.
constexpr short kDeskPair = 248;
static bool desk_ready = false;
std::optional<int> desk_attribute() { return desk_ready ? std::optional<int>(COLOR_PAIR(kDeskPair)) : std::nullopt; }

// Use black around the page only where the screen shows the two as clearly different.
static void install_desk(const Palette& palette) {
    desk_ready = false;
    if (!usable_colors() || kDeskPair >= COLOR_PAIRS || palette.monochrome) return;
    const PartColor desk{rgb_color(192, 192, 192), rgb_color(0, 0, 0)};
    const auto page = effective_color(palette, ColorPart::Text);
    const auto shown = [](PartColor chosen) {
        if (colors_matched) return screen_colors[static_cast<size_t>(screen_color_numbers(screen_colors, chosen).second)];
        const auto surface = display_color(chosen, COLORS >= 256 ? 256 : shown_color_count()).background;
        return terminal_rgb(shade_index(surface, 256));
    };
    const int around = static_cast<int>(shown(desk)), paper = static_cast<int>(shown(page));
    constexpr int clear_difference = 36; // Of 255, in red, green or blue.
    for (const int shift : {16, 8, 0})
        if (std::abs((around >> shift & 255) - (paper >> shift & 255)) >= clear_difference) desk_ready = true;
    if (desk_ready) install_pair(kDeskPair, desk);
}

void init_theme(const Palette& original) {
    active_palette = original;
    border_ready.fill(false);
    paragraph_pairs.clear();
    desk_ready = false;
    if (!has_colors()) return;
    start_color();
    prepare_colors(original);
    const auto palette=shown_palette(original);
    // Semantic pair identifiers stay stable when the user changes a palette.
    const std::pair<Pair, ColorPart> pairs[] = {
        {MENU, ColorPart::Menu}, {MENU_SEL, ColorPart::MenuHighlight},
        {TEXT, ColorPart::Text}, {FRAME, ColorPart::Frame}, {BREAK, ColorPart::AutoBreak},
        {USER_BREAK, ColorPart::UserBreak}, {SECTION_BREAK, ColorPart::SectionBreak},
        {STATUS, ColorPart::Status}, {MESSAGE, ColorPart::Message}, {RIBBON, ColorPart::Ribbon},
        {RULER, ColorPart::Ruler}, {DIALOG, ColorPart::Dialog}, {FIELD, ColorPart::Field},
        {BUTTON_SEL, ColorPart::DialogHighlight}, {FORMAT_ITALIC, ColorPart::Italic},
        {FORMAT_DOUBLE_UNDERLINE, ColorPart::DoubleUnderline}, {FORMAT_STRIKE, ColorPart::Strike},
        {FORMAT_CAPITALS_BASELINE, ColorPart::CapitalsBaseline}, {FORMAT_HIDDEN, ColorPart::Hidden},
        {FORMAT_COMBINATION, ColorPart::Combination},
        {FORMAT_BOLD, ColorPart::Bold}, {FORMAT_UNDERLINE, ColorPart::Underline}
    };
    for (const auto& entry : pairs) {
        const auto chosen = effective_color(palette, entry.second);
        install_pair(entry.first, chosen);
    }
    // Furniture shades have the same named fallbacks as editable colours.
    // Edges take the dialog's own background, or older schemes show pale patches.
    const auto panel = effective_color(palette, ColorPart::Dialog).background;
    install_pair(EDGE_LIGHT, {scheme_shade(palette,Color::EdgeLight), panel});
    install_pair(EDGE_DARK, {scheme_shade(palette,Color::EdgeDark), panel});
    install_tints(palette);
    install_desk(palette);
    install_pair(SHADOW, {scheme_shade(palette,Color::ShadowInk), scheme_shade(palette,Color::ShadowBack)});
    install_pair(CLOSE_MARK, {Color::BrightWhite, Color::Red});
    install_pair(BUTTON, {scheme_shade(palette,Color::InkBlack), scheme_shade(palette,Color::ButtonGrey)});
    // Each surface needs its own pair because curses pairs also fix the background.
    const std::pair<Pair, ColorPart> letter_surfaces[] = {
        {MENU_LETTER, ColorPart::Menu}, {MENU_SELECTED_LETTER, ColorPart::MenuHighlight},
        {DIALOG_LETTER, ColorPart::Dialog}, {DIALOG_SELECTED_LETTER, ColorPart::DialogHighlight}
    };
    for (const auto& entry : letter_surfaces) {
        const bool highlighted = entry.first == MENU_SELECTED_LETTER || entry.first == DIALOG_SELECTED_LETTER;
        const auto letter = highlighted ? ColorPart::HighlightedLetter : ColorPart::MenuLetter;
        install_pair(entry.first, shortcut_color(effective_color(palette, entry.second),
            palette.parts[static_cast<size_t>(letter)].foreground, COLORS >= 256 || colors_matched ? 256 : shown_color_count()));
    }
}

int attribute(Pair pair) {
    if (usable_colors()) {
        int result = pair_attribute(pair);
        if (pair == FRAME || pair == CLOSE_MARK) result |= A_BOLD;
        return result;
    }
    switch (pair) {
        case MENU: case STATUS: case MESSAGE: case RIBBON: case RULER: case DIALOG: return A_REVERSE;
        case CLOSE_MARK: return A_REVERSE | A_BOLD;
        case BREAK: return A_DIM;
        case FRAME: return A_BOLD;
        default: return A_NORMAL;
    }
}

// MS 1989 Appendix CHP clr definitions also define PAP border colours.
int border_attribute(unsigned color) {
    if (!usable_colors() || monochrome_theme()) return attribute(TEXT);
    constexpr short border_pairs = 240; // Eight private pairs for stored border inks.
    // COLOR_PAIR holds eight bits, so a higher pair would wrap to another one;
    // below them lie the normal pairs and their shadowed copies.
    static_assert(border_pairs + 8 <= 256);
    static_assert(border_pairs >= 2 * (kTintPair + static_cast<short>(Tint::Count)));
    const short pair = border_pairs + static_cast<short>(color & 7); // PAP bclr is a three-bit colour index.
    if (pair >= COLOR_PAIRS) return attribute(TEXT);
    // Choosing a readable ink takes a while, so each is chosen once per scheme.
    if (border_ready[color & 7]) return COLOR_PAIR(pair);
    border_ready[color & 7] = true;
    const auto page = effective_color(active_palette, ColorPart::Text);
    auto ink = paragraph_inks[color & 7];
    if (color_contrast(ink, page.background) < 300) ink = page.foreground;
    install_pair(pair, {ink, page.background});
    return COLOR_PAIR(pair);
}

// Shading mixes ink into the page. On screen the page has the scheme's own color, so black ink
// becomes its text color, as it does for letters, and white adds nothing. That way more
// shading always stands out more, on a dark page too. Color 8 is the quiet shade behind fields.
static Color paragraph_surface(unsigned percent, unsigned color) {
    if (color >= 8) return paragraph_shade_color(active_palette, percent);
    constexpr unsigned black = 0, white = 7;
    const auto page = effective_color(active_palette, ColorPart::Text);
    const auto shown = [](Color shade) { return static_cast<int>(terminal_rgb(shade_index(shade, 256))); };
    // Starting at the quiet shade keeps even 10% visible, where 256 colors have no smaller step.
    const int paper = shown(paragraph_shade_color(active_palette, 10));
    const int ink = color == black ? shown(page.foreground) : color == white ? paper : shown(paragraph_inks[color]);
    const int share = static_cast<int>(std::min(percent, 100u));
    const auto mixed = [&](int shift) { return (((paper >> shift) & 255) * (100 - share) + ((ink >> shift) & 255) * share) / 100; };
    return rgb_color(mixed(16), mixed(8), mixed(0));
}

// Colour screens use stable ink/surface pairs; limited screens pattern blank cells with CP437 shades.
static bool shades_in_color() { return usable_colors() && COLORS>=256 && COLOR_PAIRS>2048 && !monochrome_theme(); }

static void shade_cells(int row, int left, int width, unsigned percent, bool coloured, Color surface) {
    const auto shade=from_utf8(symbol(percent<34 ? Symbol::ShadeLight : percent<67 ? Symbol::ShadeMedium : Symbol::ShadeDark));
#if defined(__DJGPP__)
    if (!coloured) {
        // Straight into the window's cells: a shaded line is drawn again for every letter typed in it.
        const chtype pattern = dos_screen_byte(shade.front());
        chtype* const cells = stdscr->_y[row];
        const int last = std::min(left + width, COLS);
        for (int column = std::max(left, 0); column < last; ++column)
            if ((cells[column] & A_CHARTEXT) == ' ') cells[column] = (cells[column] & ~A_CHARTEXT) | pattern;
        touchline(stdscr, row, 1);
        return;
    }
#endif
    for (int column = left; column < left + width; ++column) {
        cchar_t cell{};
        wchar_t characters[CCHARW_MAX]{};
        attr_t attributes = 0;
        short pair = 0;
        if (mvin_wch(row, column, &cell) == ERR) continue;
        getcchar(&cell, characters, &attributes, &pair, nullptr);
        if (!coloured) {
            if (characters[0]==L' ') {
                characters[0] = static_cast<wchar_t>(shade.front());
                setcchar(&cell,characters,attributes,pair,nullptr);
                mvadd_wch(row,column,&cell);
            }
            continue;
        }
        short foreground = 0, background = 0;
        if (pair_content(pair, &foreground, &background) == ERR) continue;
        auto ink = terminal_rgb(foreground);
        if (color_contrast(ink,surface)<450)
            ink=color_contrast(Color::Black,surface)>color_contrast(Color::BrightWhite,surface) ? Color::Black : Color::BrightWhite;
        const auto key=std::pair(static_cast<short>(shade_index(ink,256)),static_cast<short>(shade_index(surface,256)));
        auto found=paragraph_pairs.find(key);
        if (found==paragraph_pairs.end()) {
            const size_t next=2048+paragraph_pairs.size(); // Beyond ordinary, border and shadow pairs.
            if (next>=static_cast<size_t>(std::min(COLOR_PAIRS,32767))) continue;
            const auto derived=static_cast<short>(next);
            install_pair(derived,{ink,surface});
            found=paragraph_pairs.emplace(key,derived).first;
        }
        const short derived=found->second;
        setcchar(&cell, characters, attributes, derived, nullptr);
        mvadd_wch(row, column, &cell);
    }
}

void paragraph_shade(int row, int left, int width, unsigned percent,unsigned color) {
    if (!percent) return;
    const bool coloured=shades_in_color();
    if (!coloured && color>=8) return; // Existing field labels keep their cheap limited-screen path.
    const auto page = effective_color(active_palette, ColorPart::Text);
    shade_cells(row, left, width, percent, coloured, coloured ? paragraph_surface(percent,color) : page.background);
}

// Gray on the preview's paper, which has the color of a dialog field.
void paper_shade(int row, int left, int width, unsigned percent) {
    if (!percent) return;
    const auto paper = effective_color(active_palette, ColorPart::Field).background;
    const int shown = static_cast<int>(terminal_rgb(shade_index(paper, 256)));
    constexpr unsigned lightest = 12; // Less can't be told from the paper.
    const int light = 100 - static_cast<int>(std::clamp(percent, lightest, 100u));
    const auto mixed = [&](int shift) { return ((shown >> shift) & 255) * light / 100; };
    shade_cells(row, left, width, percent, shades_in_color(), rgb_color(mixed(16), mixed(8), mixed(0)));
}

// Change attributes only: covered letters remain recognisable beneath the shadow.
void shadow(int top, int left, int height, int width) {
    const auto darken = [](int row, int column) {
        if (row < 0 || row >= LINES || column < 0 || column >= COLS) return;
        cchar_t cell{};
        wchar_t characters[CCHARW_MAX]{};
        attr_t attributes = 0;
        short pair = 0;
        if (mvin_wch(row, column, &cell) == ERR) return;
        getcchar(&cell, characters, &attributes, &pair, nullptr);
        short shadow_pair=usable_colors()?SHADOW:0;
        // Preserve Platen's approved shadow; other schemes dim each covered surface.
        const short derived_pair=kTintPair+static_cast<short>(Tint::Count)+pair;
        if(usable_colors() && COLORS>=256 && active_palette.scheme>=4 && derived_pair<COLOR_PAIRS) {
            short foreground=0, background=0;
            if(pair_content(pair,&foreground,&background)!=ERR && foreground>=0 && background>=0) {
                const auto page=effective_color(active_palette,ColorPart::Text).background;
                const auto page_rgb=terminal_rgb(shade_index(page,256));
                // Contrast against white identifies the preview's dark-page branch.
                const bool dark_page=color_contrast(page_rgb,rgb_color(255,255,255))>420;
                install_pair(derived_pair,shadow_colors({terminal_rgb(foreground),terminal_rgb(background)},dark_page));
                shadow_pair=derived_pair;
            }
        }
        setcchar(&cell, characters, usable_colors() ? A_NORMAL : A_DIM, shadow_pair, nullptr);
        mvadd_wch(row, column, &cell);
    };
    for (int row = 1; row <= height; ++row) {
        darken(top + row, left + width);
        darken(top + row, left + width + 1);
    }
    for (int column = 2; column < width + 2; ++column) darken(top + height, left + column);
}

// Raised edges are mixed for boxes. A menu of another colour uses its own quiet ink,
// or pale bands would cross it.
int edge_attribute(Pair edge, Pair surface) {
    const bool same_surface = surface != MENU || effective_color(active_palette, ColorPart::Menu).background ==
        effective_color(active_palette, ColorPart::Dialog).background;
    return same_surface ? attribute(edge) : tinted(Tint::MenuSoft, MENU);
}

}  // namespace ep::ui
