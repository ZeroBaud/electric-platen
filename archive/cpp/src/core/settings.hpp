#pragma once
// Plain-text display preferences, independent of terminals and file locations.
#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ep {

// Choices that affect the screen without changing document contents or pagination.
struct ViewSettings {
    // Let returning users go straight to their document.
    bool splash_screen = true;
    bool mouse = true; // Give the terminal its own selection back when disabled.
    bool layout = false; // Reopen documents in the last chosen editing view.
    bool printed_breaks = false; // Break lines where the printer will.
    bool ruler = false;
    bool ribbon = true;
    bool status_bar = true;
    bool tabs = true;
    bool paragraph_marks = false;
    bool spaces = false;
    bool menu = true;
    bool window_borders = true;
    bool message_bar = true;
    bool horizontal_scroll = true;
    bool vertical_scroll = true;
    bool line_numbers = true;
    // Compare drafts so accepting unchanged preferences does not rewrite the file.
    bool operator==(const ViewSettings&) const = default;
};

// Show All is derived so individual symbol choices cannot disagree with it.
bool show_all(const ViewSettings& view);
// Toggle all three symbol choices together.
void set_show_all(ViewSettings& view, bool enabled);

// DOS choices and named Platen shades remain independent of curses pair numbers.
enum class Color { Black, Red, Green, Yellow, Blue, Magenta, Cyan, White,
    DarkGrey, BrightRed, BrightGreen, BrightYellow, BrightBlue, BrightMagenta, BrightCyan, BrightWhite,
    Inherit, // Optional formatting follows the document foreground.
    PageBlue, // Deep blue writing surface (palette 18).
    PageInk, // Soft white document text (253).
    PaperWhite, // Bright titles and emphasis (231).
    BarGrey, // Neutral menu and panel surface (252).
    InkBlack, // Dark panel lettering (16).
    HotRed, // Shortcut letters (160).
    EdgeLight, // Lit raised edges (231).
    EdgeDark, // Shaded raised edges (243).
    RibbonBlue, // Muted ribbon surface (61).
    RulerBlue, // Ruler surface (24).
    TitleTeal, // Title and hint strips (30).
    FieldWhite, // Sunken editing surface (255).
    AccentBlue, // Selection and default action (25).
    ShadowBack, // Darkened underlying background (233).
    ShadowInk, // Darkened underlying characters (240).
    ButtonGrey, // Raised secondary buttons (247).
    ControlGrey, // Ribbon controls and arrow cells (250).
    TrackGrey, // Quiet scroll track and ruler gutter (236).
    RulerTick, // Muted ruler ticks (74).
    RulerNumber, // Brighter ruler numerals (159).
    ItalicInk // Warm italic lettering (229).
};
// Number of named basic colours available on every supported colour terminal.
constexpr int kBasicColorCount = 8;
// Number of saved explicit colours, excluding the inheritance choice.
constexpr int kColorCount = 16;
// Number of complete starting palettes in the scheme picker.
extern const int kColorSchemeCount;
// Every independently editable part of the screen, in dialog order.
enum class ColorPart {
    Text, Frame, Ribbon, Ruler, Menu, MenuHighlight, MenuLetter, Status, Message,
    Dialog, Field, DialogHighlight, HighlightedLetter, AutoBreak, UserBreak, SectionBreak,
    Italic, DoubleUnderline, Strike, CapitalsBaseline, Hidden, Combination, Bold, Underline, Count
};
// One foreground and background choice; document decorations inherit its background.
struct PartColor {
    Color foreground;
    Color background;
    // Compare choices when checking a draft against its starting scheme.
    bool operator==(const PartColor&) const = default;
};
// Number of editable parts, also bounds the saved palette.
constexpr size_t kColorPartCount = static_cast<size_t>(ColorPart::Count);
// A complete palette and the attribute fallback chosen by the monochrome scheme.
struct Palette {
    std::array<PartColor, kColorPartCount> parts;
    bool monochrome = false;
    bool scheme_selected = false; // An explicit picker choice replaces a retained future name.
    int scheme = 0; // Retain the reset baseline even after one part is customised.
    // Compare displayed choices independently of the reset baseline.
    bool operator==(const Palette& other) const { return parts == other.parts && monochrome == other.monochrome; }
};
// Named starting palettes; every scheme supplies every part.
enum class ColorScheme { Platen, Blue, Black, BlackAndWhite };
// Published name and group keep the picker and file writer in agreement.
std::string_view scheme_name(int scheme);
std::string_view scheme_group(int scheme);
// Packed RGB colours retain exact scheme values until the screen reduces them.
Color rgb_color(int red, int green, int blue);
// RGB for a fixed xterm cube or grey entry, independent of terminal palette changes.
Color terminal_rgb(int entry);
// Quantise a complete draft and separate its structural surfaces.
Palette terminal_palette(const Palette& palette);
// Contrast between exact RGB colours in hundredths, rounded down: 450 means 4.5 to 1.
int color_contrast(Color first, Color second);
// Soft metadata, icons and accents retain contrast on their actual surfaces.
std::array<PartColor,5> scheme_tints(const Palette& palette);
// Darken covered cells without losing the underlying surface or text.
PartColor shadow_colors(PartColor covered, bool dark_page);
// Background for a shaded paragraph: a step from the page toward its text, and
// always a different one of the 256 fixed shades than the page itself.
Color paragraph_shade_color(const Palette& palette, unsigned percent);
// Derive furniture from the same bases as editable surfaces.
Color scheme_shade(const Palette& palette, Color shade);
// Return a complete, visible starting palette.
Palette color_scheme(ColorScheme scheme);
// Return the matching scheme index, or -1 for custom effective colours or attributes.
int matching_scheme(const Palette& palette);
// Restore one part from the last chosen scheme without changing the other parts.
void reset_color_part(Palette& palette, ColorPart part, ColorScheme scheme);
// Human-readable names used by the dialog and settings file.
std::string_view color_name(Color color);
// Stable settings suffix for a part.
std::string_view color_part_name(ColorPart part);
// Label for the part picker.
std::string_view color_part_label(ColorPart part);
// Decorations and formatting inherit the document background.
bool text_color_only(ColorPart part);
// Resolve an inherited background for display and validation.
PartColor effective_color(const Palette& palette, ColorPart part);
// Choose a shortcut foreground on its actual surface, falling back when it would disappear.
PartColor shortcut_color(PartColor surface, Color letter, int available_colors);
// Map named Platen shades to the available palette without changing saved choices.
int shade_index(Color color, int available_colors);
// Reduce colours for display only and repair collisions after reduction.
PartColor display_color(PartColor chosen, int available_colors);
// Choose a formatting surface; existing formatting kinds take precedence.
ColorPart formatting_part(const Palette& palette, ColorPart kind, bool bold, bool underline);
// Return the first invisible part, if any.
std::optional<ColorPart> invisible_part(const Palette& palette);

// Number of colours a PC text screen shows at once. VGA lets a program choose each of them.
constexpr size_t kScreenColorCount = 16;
// The exact colours a screen is showing, by colour number.
using ScreenColors = std::array<Color, kScreenColorCount>;
// Text and surface drawn together, and how much of the screen they cover.
struct UsedColors {
    PartColor colors;   // exact RGB
    int ink_weight;     // the bigger, the closer it is matched
    int surface_weight;
};
// Every combination the editor draws with a palette, in exact colours.
std::vector<UsedColors> used_colors(const Palette& palette);
// Choose the sixteen colours that serve these best. The nearest ones are merged,
// but never a text with its own surface, nor two of the surfaces kept apart.
ScreenColors choose_screen_colors(const std::vector<UsedColors>& used, const std::vector<Color>& kept_apart);
// The sixteen colours for a palette.
ScreenColors choose_screen_colors(const Palette& palette);
// The PC's own sixteen colours, in the order of Color.
ScreenColors standard_screen_colors();
// Colour numbers for a combination: the nearest surface, then the nearest text that
// stays as readable as it was, up to a contrast of 4.5 to 1.
std::pair<int, int> screen_color_numbers(const ScreenColors& screen, PartColor chosen);
// Whether the screen has a colour near enough to stand for this one in a sample of it.
bool screen_can_show(const ScreenColors& screen, Color color);

// Splash surfaces follow the approved paper and platen drawing.
std::array<PartColor, 13> splash_colors(const Palette& palette);

// Original lines accompany the choices so future settings survive an older program.
struct SettingsFile {
    ViewSettings view;
    Palette palette = color_scheme(ColorScheme::Platen);
    std::vector<std::string> lines;
    std::string printer;        // The name of the chosen printer; empty until one is chosen.
    std::string preview_screen; // DOS: the video mode for Print Preview, such as 640x480x16; empty for the best.
    std::string unknown_scheme; // Preserve newer names while displaying the safe default.
};

// Read boolean and colour choices; absent or invalid values use visible defaults.
SettingsFile parse_settings(std::string_view bytes);
// Update known lines and append missing names, keeping unknown lines in place.
std::string format_settings(const SettingsFile& settings);

// Return the colour in a grid row, with bright variants in the second column.
Color color_grid_entry(int row, int column);
// Translate either case of A to P, respecting the terminal's colour count.
std::optional<Color> color_from_letter(char letter, int available);
// Warn about low VGA luminance contrast and unreliable green/blue combinations.
bool hard_to_read(PartColor chosen);
}  // namespace ep
