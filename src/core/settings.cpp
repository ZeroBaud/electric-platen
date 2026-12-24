#include "core/settings.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <sstream>

namespace ep {
namespace {

// A stored name and the display choice it controls; future sections can add other types.
struct SettingName {
    const char* name;
    bool ViewSettings::*member;
};

// Keep file names in one list so reading and writing always agree.
constexpr std::array<SettingName, 12> kSettingNames = {{
    {"ruler", &ViewSettings::ruler}, {"ribbon", &ViewSettings::ribbon},
    {"status_bar", &ViewSettings::status_bar},
    {"tabs", &ViewSettings::tabs}, {"paragraph_marks", &ViewSettings::paragraph_marks},
    {"spaces", &ViewSettings::spaces}, {"menu", &ViewSettings::menu},
    {"window_borders", &ViewSettings::window_borders}, {"message_bar", &ViewSettings::message_bar},
    {"horizontal_scroll", &ViewSettings::horizontal_scroll},
    {"vertical_scroll", &ViewSettings::vertical_scroll}, {"line_numbers", &ViewSettings::line_numbers},
}};

// Ignore surrounding whitespace, including CR from DOS and Windows files.
std::string_view trimmed(std::string_view value) {
    const auto first = value.find_first_not_of(" \t\r");
    if (first == std::string_view::npos) return {};
    return value.substr(first, value.find_last_not_of(" \t\r") - first + 1);
}

// Identify a known assignment without treating a commented-out setting as active.
const SettingName* setting_for(std::string_view line) {
    line = line.substr(0, line.find('#'));
    const auto equals = line.find('=');
    if (equals == std::string_view::npos) return nullptr;
    const auto name = trimmed(line.substr(0, equals));
    for (const auto& setting : kSettingNames)
        if (name == setting.name) return &setting;
    return nullptr;
}

}  // namespace

// Blue's defaults changed a few times while every colour was written to the
// file, so a file holding an earlier default is not a choice the user made.
static bool was_blue_default(const Palette& palette) {
    // Every foreground these parts once had by default, besides today's.
    constexpr std::pair<ColorPart, Color> earlier[] = {
        {ColorPart::SectionBreak, Color::Green}, {ColorPart::DoubleUnderline, Color::Green},
        {ColorPart::Combination, Color::Magenta}, {ColorPart::Strike, Color::Red}, {ColorPart::Hidden, Color::Black}};
    const auto blue = color_scheme(ColorScheme::Blue);
    auto updated = palette;
    for (const auto& [part, color] : earlier) {
        const auto index = static_cast<size_t>(part);
        if (updated.parts[index].foreground == color) updated.parts[index] = blue.parts[index];
    }
    return updated == blue;
}

// Parse assignments while retaining the original lines for a later save.
SettingsFile parse_settings(std::string_view bytes) {
    SettingsFile settings;
    std::istringstream input{std::string(bytes)};
    std::string line;
    const ViewSettings defaults;
    bool legacy_all = false;
    while (std::getline(input, line)) {
        const auto legacy_content = std::string_view(line).substr(0, line.find('#'));
        const auto legacy_equals = legacy_content.find('=');
        if (legacy_equals != std::string_view::npos &&
            trimmed(legacy_content.substr(0, legacy_equals)) == "show_all") {
            // Old Show All overrode individual choices, regardless of assignment order.
            const auto value = trimmed(legacy_content.substr(legacy_equals + 1));
            legacy_all = value == "on" || value == "true" || value == "1";
            continue;
        }
        settings.lines.push_back(line);
        const auto* setting = setting_for(line);
        if (!setting) continue;
        const auto content = std::string_view(line).substr(0, line.find('#'));
        const auto value = trimmed(content.substr(content.find('=') + 1));
        // An invalid duplicate must reset to the default, not keep an earlier value.
        bool chosen = defaults.*(setting->member);
        if (value == "on" || value == "true" || value == "1") chosen = true;
        if (value == "off" || value == "false" || value == "0") chosen = false;
        settings.view.*(setting->member) = chosen;
    }
    if (legacy_all) set_show_all(settings.view, true);
    // Old files start with Blue; only an unchanged old palette migrates to Platen.
    settings.palette = color_scheme(ColorScheme::Blue);
    bool explicit_scheme = false;
    for (const auto& stored : settings.lines) {
        const auto content = std::string_view(stored).substr(0, stored.find('#'));
        const auto equals = content.find('=');
        if (equals == std::string_view::npos || trimmed(content.substr(0, equals)) != "color_scheme") continue;
        const auto value = trimmed(content.substr(equals + 1));
        const std::array<std::string_view, 4> names = {"platen", "blue", "black", "black_and_white"};
        for (int scheme = 0; scheme < kColorSchemeCount; ++scheme)
            if (value == names[scheme]) { settings.palette = color_scheme(static_cast<ColorScheme>(scheme)); explicit_scheme = true; }
    }
    const auto starting_palette = settings.palette;
    // Read colours after booleans; document background must be known before validation.
    for (const auto& stored : settings.lines) {
        const auto content = std::string_view(stored).substr(0, stored.find('#'));
        const auto equals = content.find('=');
        if (equals == std::string_view::npos) continue;
        const auto name = trimmed(content.substr(0, equals));
        const auto value = trimmed(content.substr(equals + 1));
        if (name == "color_attributes") { settings.palette.monochrome = value == "on"; continue; }
        for (size_t index = 0; index < kColorPartCount; ++index) {
            const auto part = static_cast<ColorPart>(index);
            if (name != "color_" + std::string(color_part_name(part))) continue;
            auto chosen = starting_palette.parts[index];
            const auto separator = value.find(" on ");
            const auto foreground = value.substr(0, separator);
            const auto background = separator == std::string_view::npos ? std::string_view{} : value.substr(separator + 4);
            for (int foreground_index = 0; foreground_index <= static_cast<int>(Color::ItalicInk); ++foreground_index) {
                if (foreground != color_name(static_cast<Color>(foreground_index))) continue;
                if (text_color_only(part) && separator == std::string_view::npos)
                    chosen.foreground = static_cast<Color>(foreground_index);
                for (int background_index = 0; background_index <= static_cast<int>(Color::ItalicInk); ++background_index)
                    if (!text_color_only(part) && background == color_name(static_cast<Color>(background_index)))
                        chosen = {static_cast<Color>(foreground_index), static_cast<Color>(background_index)};
            }
            if ((part == ColorPart::Bold || part == ColorPart::Underline) && value == "same as document text")
                chosen.foreground = Color::Inherit;
            settings.palette.parts[index] = chosen;
        }
    }
    // Repair the document first, then decorations against its final background.
    const auto defaults_palette = starting_palette;
    for (size_t index = 0; index < kColorPartCount; ++index) {
        const auto part = static_cast<ColorPart>(index);
        if (text_color_only(part)) settings.palette.parts[index].background = settings.palette.parts[0].background;
        const auto chosen = effective_color(settings.palette, part);
        if (chosen.foreground != chosen.background) continue;
        settings.palette.parts[index] = defaults_palette.parts[index];
        // A default decoration can collide with a custom document background too.
        if (effective_color(settings.palette, part).foreground == effective_color(settings.palette, part).background)
            settings.palette.parts[index].foreground = settings.palette.parts[0].foreground;
    }
    // Earlier builds always wrote every colour, so a lone changed one is a choice.
    const bool wrote_all = std::any_of(settings.lines.begin(), settings.lines.end(), [](const std::string& stored) {
        return trimmed(std::string_view(stored).substr(0, stored.find('='))) == "color_text";
    });
    if (!explicit_scheme && (settings.palette == color_scheme(ColorScheme::Blue) ||
                             (wrote_all && was_blue_default(settings.palette))))
        settings.palette = color_scheme(ColorScheme::Platen);
    return settings;
}

// Write current choices in their original places and add any missing defaults.
std::string format_settings(const SettingsFile& settings) {
    std::string output;
    std::array<bool, kSettingNames.size()> written{};
    if (settings.lines.empty()) output = "# Electric Platen preferences: on or off\n";
    for (const auto& line : settings.lines) {
        const auto name = trimmed(std::string_view(line).substr(0, line.find('=')));
        bool known_color = name == "color_attributes" || name == "color_scheme";
        for (size_t index = 0; index < kColorPartCount; ++index)
            known_color = known_color || name == "color_" + std::string(color_part_name(static_cast<ColorPart>(index)));
        if (known_color || name == "show_all") {
            const auto comment = line.find('#');
            if (comment != std::string::npos) output += line.substr(comment) + "\n";
            continue;
        }
        const auto* setting = setting_for(line);
        if (!setting) {
            output += line + "\n";
            continue;
        }
        const auto index = static_cast<size_t>(setting - kSettingNames.data());
        written[index] = true;
        output += std::string(setting->name) + " = " + (settings.view.*(setting->member) ? "on" : "off");
        // Keep a user's explanation even when normalising the assignment itself.
        const auto comment = line.find('#');
        if (comment != std::string::npos) output += " " + line.substr(comment);
        output += "\n";
    }
    for (size_t index = 0; index < kSettingNames.size(); ++index) {
        if (written[index]) continue;
        const auto& setting = kSettingNames[index];
        output += std::string(setting.name) + " = " + (settings.view.*(setting.member) ? "on\n" : "off\n");
    }
    const int base = settings.palette.scheme;
    const std::array<std::string_view, 4> scheme_names = {"platen", "blue", "black", "black_and_white"};
    const auto baseline = color_scheme(static_cast<ColorScheme>(base));
    output += "color_scheme = " + std::string(scheme_names[base]) + "\n";
    if (settings.palette.monochrome != baseline.monochrome)
        output += std::string("color_attributes = ") + (settings.palette.monochrome ? "on\n" : "off\n");
    for (size_t index = 0; index < kColorPartCount; ++index) {
        const auto part = static_cast<ColorPart>(index);
        const auto chosen = effective_color(settings.palette, part);
        if (settings.palette.parts[index] == baseline.parts[index]) continue;
        output += "color_" + std::string(color_part_name(part)) + " = " +
                  std::string(color_name(settings.palette.parts[index].foreground));
        if (!text_color_only(part)) output += " on " + std::string(color_name(chosen.background));
        output += "\n";
    }
    return output;
}

// Return the scheme mark only when every effective colour and attribute agrees.
int matching_scheme(const Palette& palette) {
    for (int scheme = 0; scheme < kColorSchemeCount; ++scheme) {
        const auto candidate = color_scheme(static_cast<ColorScheme>(scheme));
        bool matches = palette.monochrome == candidate.monochrome;
        for (size_t index = 0; index < kColorPartCount; ++index)
            matches = matches && palette.parts[index].foreground == candidate.parts[index].foreground &&
                                 effective_color(palette, static_cast<ColorPart>(index)) ==
                                 effective_color(candidate, static_cast<ColorPart>(index));
        if (matches) return scheme;
    }
    return -1;
}
// Restore only the requested stored colours, preserving all other custom choices.
void reset_color_part(Palette& palette, ColorPart part, ColorScheme scheme) {
    palette.parts[static_cast<size_t>(part)] = color_scheme(scheme).parts[static_cast<size_t>(part)];
}

}  // namespace ep

namespace ep {

bool show_all(const ViewSettings& view) { return view.tabs && view.paragraph_marks && view.spaces; }
void set_show_all(ViewSettings& view, bool enabled) {
    view.tabs = view.paragraph_marks = view.spaces = enabled;
}

std::string_view color_name(Color color) {
    // Stable file spellings include the optional formatting inheritance choice.
    constexpr std::array<std::string_view, kColorCount + 1> names = {
        "black", "red", "green", "yellow", "blue", "magenta", "cyan", "white",
        "dark grey", "bright red", "bright green", "bright yellow", "bright blue", "bright magenta",
        "bright cyan", "bright white", "same as document text"
    };
    constexpr std::array<std::string_view, 21> shades = {
        "page blue", "page ink", "paper white", "bar grey", "ink black", "hot red", "edge light", "edge dark",
        "ribbon blue", "ruler blue", "title teal", "field white", "accent blue", "shadow back", "shadow ink", "button grey", "control grey", "track grey", "ruler tick", "ruler number", "italic ink"
    };
    if (color > Color::Inherit) return shades[static_cast<size_t>(color)-17];
    return names[static_cast<size_t>(color)];
}
std::string_view color_part_name(ColorPart part) {
    // Stable names keep hand-written files independent of displayed labels.
    constexpr std::array<std::string_view, kColorPartCount> names = {
        "text", "frame", "ribbon", "ruler", "menu", "menu_highlight", "menu_letter", "status", "message",
        "dialog", "field", "dialog_highlight", "highlighted_letter", "auto_break", "user_break", "section_break",
        "italic", "double_underline", "strike", "capitals_baseline", "hidden", "combination", "bold", "underline"
    };
    return names[static_cast<size_t>(part)];
}
std::string_view color_part_label(ColorPart part) {
    // Keep each label short enough for the list beside the colour grid.
    constexpr std::array<std::string_view, kColorPartCount> labels = {
        "Document text", "Window frame", "Ribbon", "Ruler", "Menu bar", "Menu highlight", "Menu letter",
        "Status bar", "Message bar", "Dialog boxes", "Dialog fields", "Dialog highlight", "Highlighted letter",
        "Automatic page break", "User page break", "Section break", "Italic", "Double underline",
        "Strikethrough", "Small caps, raised/lowered", "Hidden", "Combinations", "Bold", "Underline"
    };
    return labels[static_cast<size_t>(part)];
}
bool text_color_only(ColorPart part) { return part >= ColorPart::AutoBreak; }
PartColor effective_color(const Palette& palette, ColorPart part) {
    auto chosen = palette.parts[static_cast<size_t>(part)];
    if (chosen.foreground == Color::Inherit) chosen.foreground = palette.parts[0].foreground;
    if (text_color_only(part)) chosen.background = palette.parts[0].background;
    return chosen;
}
std::optional<ColorPart> invisible_part(const Palette& palette) {
    for (size_t index = 0; index < kColorPartCount; ++index) {
        const auto part = static_cast<ColorPart>(index);
        const auto chosen = effective_color(palette, part);
        if (chosen.foreground == chosen.background) return part;
    }
    return std::nullopt;
}
Palette color_scheme(ColorScheme scheme) {
    using enum Color;
    Palette palette{{{
        {White, Blue}, {White, Blue}, {Black, Cyan}, {Blue, White},
        {Black, White}, {White, Black}, {Red, White}, {Black, Cyan}, {Black, Cyan},
        {Black, White}, {White, Blue}, {White, Black}, {BrightYellow, Black},
        {Cyan, Blue}, {Yellow, Blue}, {BrightGreen, Blue}, {Yellow, Blue}, {BrightGreen, Blue},
        {BrightRed, Blue}, {Cyan, Blue}, {DarkGrey, Blue}, {BrightMagenta, Blue},
        {Inherit, Blue}, {Inherit, Blue}
    }}, scheme == ColorScheme::BlackAndWhite};
#if defined(__MSDOS__) || defined(__DJGPP__)
    // DOS colour screens cannot underline; this default has not been run there.
    palette.parts[static_cast<size_t>(ColorPart::Underline)].foreground = BrightCyan;
#endif
    palette.scheme = static_cast<int>(scheme);
    if (scheme == ColorScheme::Platen) {
        palette.parts = {{{PageInk, PageBlue}, {PaperWhite, TitleTeal}, {PageInk, RibbonBlue}, {RulerTick, RulerBlue},
            {InkBlack, BarGrey}, {PaperWhite, AccentBlue}, {HotRed, BarGrey}, {InkBlack, BarGrey}, {PaperWhite, TitleTeal},
            {InkBlack, BarGrey}, {InkBlack, FieldWhite}, {PaperWhite, AccentBlue}, {BrightYellow, AccentBlue},
            {Cyan, PageBlue}, {Yellow, PageBlue}, {BrightGreen, PageBlue}, {ItalicInk, PageBlue},
            {BrightGreen, PageBlue}, {BrightRed, PageBlue}, {Cyan, PageBlue}, {DarkGrey, PageBlue},
            {BrightMagenta, PageBlue}, {Inherit, PageBlue}, {Inherit, PageBlue}}};
        return palette;
    }
    if (scheme == ColorScheme::Blue) return palette;
    for (auto& part : palette.parts) {
        part.foreground = White;
        part.background = Black;
    }
    // Reverse structural surfaces, leaving document decorations on black.
    for (const auto part : {ColorPart::Ribbon, ColorPart::Ruler, ColorPart::Menu, ColorPart::Dialog,
                            ColorPart::Status, ColorPart::Message})
        palette.parts[static_cast<size_t>(part)] = {Black, White};
    if (scheme == ColorScheme::Black) {
        // As in the Blue scheme, the ribbon must not blend into the menu bar above it.
        palette.parts[static_cast<size_t>(ColorPart::Ribbon)] = {Black, Cyan};
        // Hidden text needs its own visible colour against the black document.
        const std::array<Color, 9> decoration_colors = {Cyan, Yellow, Green, Yellow, Green, Red, Cyan, Blue, Magenta};
        for (size_t index = 0; index < decoration_colors.size(); ++index)
            palette.parts[static_cast<size_t>(ColorPart::AutoBreak) + index].foreground = decoration_colors[index];
    }
    palette.parts[static_cast<size_t>(ColorPart::Bold)].foreground = Inherit;
    palette.parts[static_cast<size_t>(ColorPart::Underline)].foreground = Inherit;
#if defined(__MSDOS__) || defined(__DJGPP__)
    // DOS colour screens cannot underline; this default has not been run there.
    palette.parts[static_cast<size_t>(ColorPart::Underline)].foreground = BrightCyan;
#endif
    palette.parts[static_cast<size_t>(ColorPart::HighlightedLetter)] = {BrightYellow, Black};
    if (scheme == ColorScheme::Black)
        palette.parts[static_cast<size_t>(ColorPart::Hidden)].foreground = DarkGrey;
    return palette;
}
// Compare after terminal reduction so bright colours cannot disappear on eight-colour screens.
PartColor shortcut_color(PartColor surface, Color letter, int available_colors) {
    const auto reduced = display_color(surface, available_colors);
    const auto reduced_letter = static_cast<Color>(shade_index(letter, available_colors));
    if (available_colors >= 256) {
        if (reduced_letter != reduced.background) surface.foreground = letter;
    } else {
        surface = reduced;
        if (reduced_letter != surface.background) surface.foreground = reduced_letter;
    }
    return surface;
}
// Each mock-up shade has an explicit DOS and eight-colour stand-in.
int shade_index(Color color, int available_colors) {
    // Palette number, sixteen-colour stand-in, eight-colour stand-in, in shade order.
    constexpr int shades[][3] = {
        {18,4,4}, {253,7,7}, {231,15,7}, {252,7,7}, {16,0,0}, {160,1,1},
        {231,15,7}, {243,8,0}, {61,5,5}, {24,4,4}, {30,6,6}, {255,15,7},
        {25,4,4}, {233,0,0}, {240,8,7}, {247,7,7}, {250,7,7}, {236,8,0}, {74,6,6}, {159,14,6}, {229,11,3}
    };
    if (available_colors < 8) return 0;
    if (color > Color::Inherit && color <= Color::ItalicInk) return shades[static_cast<int>(color)-17][available_colors >= 256 ? 0 : available_colors >= 16 ? 1 : 2];
    return static_cast<int>(color) % (available_colors >= 16 ? 16 : 8);
}
// Reduce only for display, repairing collisions after terminal reduction.
PartColor display_color(PartColor chosen, int available_colors) {
    chosen.foreground = static_cast<Color>(shade_index(chosen.foreground, available_colors));
    chosen.background = static_cast<Color>(shade_index(chosen.background, available_colors));
    if (chosen.foreground == chosen.background)
        chosen.foreground = chosen.background == Color::White ? Color::Black : Color::White;
    return chosen;
}
// Bold wins when both optional colours are set; established formatting colours win over both.
ColorPart formatting_part(const Palette& palette, ColorPart kind, bool bold, bool underline) {
    if (kind != ColorPart::Text) return kind;
    if (bold && palette.parts[static_cast<size_t>(ColorPart::Bold)].foreground != Color::Inherit)
        return ColorPart::Bold;
    if (underline && palette.parts[static_cast<size_t>(ColorPart::Underline)].foreground != Color::Inherit)
        return ColorPart::Underline;
    return ColorPart::Text;
}
// Visual order pairs each base colour with its brighter version, independent of saved numbers.
Color color_grid_entry(int row, int column) {
    const Color order[] = {Color::Black, Color::Blue, Color::Green, Color::Cyan,
                           Color::Red, Color::Magenta, Color::Yellow, Color::White};
    return static_cast<Color>(static_cast<int>(order[row]) + column * kBasicColorCount);
}
// Letter order follows the displayed VGA names rather than the saved enum order.
std::optional<Color> color_from_letter(char letter, int available) {
    const int position = letter >= 'a' && letter <= 'p' ? letter - 'a' : letter - 'A';
    if (position < 0 || position >= available || position >= kColorCount) return std::nullopt;
    return color_grid_entry(position % kBasicColorCount, position / kBasicColorCount);
}
// Convert a standard VGA channel to linear light for the relative-luminance ratio.
static double linear_channel(int channel) {
    const double scaled = channel / 255.0;
    return scaled <= 0.04045 ? scaled / 12.92 : std::pow((scaled + 0.055) / 1.055, 2.4);
}
// Standard VGA RGB values follow the stored colour order, including brown (Yellow).
bool hard_to_read(PartColor chosen) {
    // Eight base and eight bright RGB triples are data, independent of terminal mappings.
    constexpr int kVgaRgb[kColorCount][3] = {
        {0,0,0}, {170,0,0}, {0,170,0}, {170,85,0}, {0,0,170}, {170,0,170}, {0,170,170}, {170,170,170},
        {85,85,85}, {255,85,85}, {85,255,85}, {255,255,85}, {85,85,255}, {255,85,255}, {85,255,255}, {255,255,255}
    };
    // Many terminals draw green darker than VGA, making green on blue nearly disappear.
    if ((chosen.foreground == Color::Green && chosen.background == Color::Blue) ||
        (chosen.foreground == Color::Blue && chosen.background == Color::Green)) return true;
    // The VGA table's yellow is brown. Most terminals draw a much lighter yellow, clear on blue.
    if ((chosen.foreground == Color::Yellow && chosen.background == Color::Blue) ||
        (chosen.foreground == Color::Blue && chosen.background == Color::Yellow)) return false;
    // Callers resolve inheritance before comparing the two actual colours.
    // Weight linear light by the standard relative-luminance channel sensitivities.
    const auto luminance = [&](Color color) {
        color = static_cast<Color>(shade_index(color, 16));
        const auto& channels = kVgaRgb[static_cast<int>(color)];
        return 0.2126 * linear_channel(channels[0]) + 0.7152 * linear_channel(channels[1]) +
               0.0722 * linear_channel(channels[2]);
    };
    const double foreground = luminance(chosen.foreground);
    const double background = luminance(chosen.background);
    return (std::max(foreground, background) + 0.05) / (std::min(foreground, background) + 0.05) < 3.0;
}
}
