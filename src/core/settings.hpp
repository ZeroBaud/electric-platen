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

// The sixteen DOS screen colours, independent of curses numeric values.
enum class Color { Black, Red, Green, Yellow, Blue, Magenta, Cyan, White,
    DarkGrey, BrightRed, BrightGreen, BrightYellow, BrightBlue, BrightMagenta, BrightCyan, BrightWhite,
    Inherit }; // Optional formatting colours can follow the document foreground.
// Number of named basic colours available on every supported colour terminal.
constexpr int kBasicColorCount = 8;
// Number of saved explicit colours, excluding the inheritance choice.
constexpr int kColorCount = 16;
// Number of complete starting palettes in the scheme picker.
constexpr int kColorSchemeCount = 3;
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
    // Compare whole drafts to avoid rewriting unchanged preferences.
    bool operator==(const Palette&) const = default;
};
// Named starting palettes; every scheme supplies every part.
enum class ColorScheme { Blue, Black, BlackAndWhite };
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
// Reduce colours for display only and repair collisions after reduction.
PartColor display_color(PartColor chosen, int available_colors);
// Choose a formatting surface; existing formatting kinds take precedence.
ColorPart formatting_part(const Palette& palette, ColorPart kind, bool bold, bool underline);
// Return the first invisible part, if any.
std::optional<ColorPart> invisible_part(const Palette& palette);

// Original lines accompany the choices so future settings survive an older program.
struct SettingsFile {
    ViewSettings view;
    Palette palette = color_scheme(ColorScheme::Blue);
    std::vector<std::string> lines;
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
