#include "core/settings.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <sstream>
#include <cstdio>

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


// The twelve base colours are the only per-scheme design data.
struct SchemeData {
    const char* name; // Stable display and settings name.
    const char* group; // Nonselectable heading in the picker.
    std::array<unsigned, 12> base; // Page, text, bar, panel, field, accent, ribbon, title, letter, italic, rule, icon.
};
// Places in SchemeData::base.
enum SchemeBase : size_t { Page, PageText, Bar, Panel, FieldBack, Accent, RibbonBack, TitleBack, Letter, ItalicBase, Rule, Icon };
// Break lines and character formats follow the surfaces in ColorPart.
static constexpr size_t first_formatting = static_cast<size_t>(ColorPart::AutoBreak);
static constexpr SchemeData schemes[] = {
    {"Platen", "Retro", {{0x000087,0xdadada,0xd0d0d0,0xd0d0d0,0xeeeeee,0x005faf,0x5f5faf,0x008787,0xd70000,0xffffaf,0x00afaf,0xaf8700}}},
    {"Classic Blue", "Retro", {{0x0000aa,0xffffff,0xaaaaaa,0xaaaaaa,0x0000aa,0x000000,0x00aaaa,0x0000aa,0xaa0000,0xffff55,0x55ffff,0xaa5500}}},
    {"Black", "Retro", {{0x000000,0xaaaaaa,0xaaaaaa,0xaaaaaa,0x000000,0x0000aa,0x00aaaa,0x555555,0xaa0000,0xffff55,0x55ffff,0xaa5500}}},
    {"Black and White", "Retro", {{0x000000,0xc6c6c6,0xc6c6c6,0xc6c6c6,0xffffff,0x000000,0x3a3a3a,0x6c6c6c,0x000000,0xffffff,0x9e9e9e,0x444444}}},
    {"Amber", "Retro", {{0x1a0f00,0xffb000,0x3a2400,0x2e1c00,0x1a0f00,0xffb000,0x875f00,0xaf8700,0xffe0a0,0xffd070,0xc08000,0xffc040}}},
    {"Green", "Retro", {{0x001405,0x33ff66,0x002e10,0x00260d,0x001405,0x33ff66,0x003d16,0x005a20,0xc8ffd4,0xa0ffb8,0x1fb84a,0x80ff9c}}},
    {"Dracula", "Dark", {{0x282a36,0xf8f8f2,0x44475a,0x343746,0x282a36,0xbd93f9,0x44475a,0x6272a4,0xff79c6,0xf1fa8c,0x8be9fd,0xffb86c}}},
    {"Nord", "Dark", {{0x2e3440,0xd8dee9,0x434c5e,0x3b4252,0x2e3440,0x88c0d0,0x4c566a,0x5e81ac,0xebcb8b,0xa3be8c,0x81a1c1,0xd08770}}},
    {"Tokyo Night", "Dark", {{0x1a1b26,0xc0caf5,0x292e42,0x292e42,0x16161e,0x7aa2f7,0x3b4261,0x3b4261,0xff9e64,0xbb9af7,0x7dcfff,0xe0af68}}},
    {"Catppuccin", "Dark", {{0x1e1e2e,0xcdd6f4,0x313244,0x313244,0x1e1e2e,0xcba6f7,0x45475a,0x585b70,0xf5c2e7,0xf9e2af,0x94e2d5,0xfab387}}},
    {"Gruvbox", "Dark", {{0x282828,0xebdbb2,0x504945,0x3c3836,0x1d2021,0xfabd2f,0x504945,0x458588,0xfe8019,0xd3869b,0x8ec07c,0xb8bb26}}},
    {"One Dark", "Dark", {{0x282c34,0xabb2bf,0x3a3f4b,0x333842,0x21252b,0x61afef,0x3e4451,0x4b5263,0xe06c75,0xe5c07b,0x56b6c2,0xd19a66}}},
    {"Solarized Dark", "Dark", {{0x002b36,0x93a1a1,0x073642,0x073642,0x002b36,0x268bd2,0x0a4552,0x586e75,0xcb4b16,0xb58900,0x2aa198,0x859900}}},
    {"Solarized Light", "Light", {{0xfdf6e3,0x586e75,0xeee8d5,0xeee8d5,0xfdf6e3,0x268bd2,0x93a1a1,0x2aa198,0xdc322f,0x6c71c4,0x2aa198,0xb58900}}},
    {"Paper", "Light", {{0xffffff,0x1c1c1c,0xe8e8e8,0xececec,0xffffff,0x303030,0xdcdcdc,0x444444,0xb00020,0x5a4a78,0x8a8a8a,0x8a6d1d}}},
    {"Aubergine", "App-inspired", {{0xffffff,0x1d1c1d,0x4a154b,0xf4ecf4,0xffffff,0x1264a3,0x611f69,0x350d36,0xe01e5a,0x611f69,0x2a8a68,0xd99a1c}}},
    {"Lounge", "App-inspired", {{0x313338,0xdbdee1,0x1e1f22,0x2b2d31,0x1e1f22,0x5865f2,0x383a40,0x404249,0xf0b232,0xc9b6ff,0x80848e,0x23a55a}}},
    {"Ember", "App-inspired", {{0x0e1113,0xdde3e8,0x1a1e21,0x20262a,0x0b0e10,0xff4500,0x2a3136,0x33393e,0xff8b60,0xffd0a8,0xff6a33,0xffb000}}},
    {"Blackout", "App-inspired", {{0x000000,0xe7e9ea,0x16181c,0x16181c,0x000000,0x1d9bf0,0x202327,0x2f3336,0x1d9bf0,0xffd400,0x71767b,0x00ba7c}}},
    {"Harbor", "App-inspired", {{0xffffff,0x1c1e21,0x1877f2,0xf0f2f5,0xffffff,0x1877f2,0xe4e6eb,0x3a5a98,0x0a56c2,0x5b3f9e,0x7a8797,0xf0a020}}},
    {"Encore", "App-inspired", {{0x121212,0xe6e6e6,0x000000,0x242424,0x121212,0x1ed760,0x2a2a2a,0x333333,0x1ed760,0xb3e6c5,0x1db954,0xf59b23}}},
    {"Night Shift", "App-inspired", {{0x0d1117,0xe6edf3,0x161b22,0x1c2128,0x0d1117,0x2f81f7,0x21262d,0x30363d,0xf78166,0xd2a8ff,0x3fb950,0xd29922}}},
    {"Notebook", "App-inspired", {{0xfffefc,0x37352f,0xf3f1ed,0xf7f6f3,0xffffff,0x4a6f8a,0xebe8e2,0xded9d0,0xb5533c,0x6b5a48,0xa8a297,0xa88a4a}}},
};
// Count follows the table so adding a scheme needs only one row.
const int kColorSchemeCount = static_cast<int>(std::size(schemes));
// Names come from the same table as the colours.
std::string_view scheme_name(int scheme) { return schemes[scheme].name; }
// Groups remain data when another scheme is added.
std::string_view scheme_group(int scheme) { return schemes[scheme].group; }
// Offset packed colours beyond all historical named shades.
Color rgb_color(int red, int green, int blue) { return static_cast<Color>(0x1000000 + (red << 16) + (green << 8) + blue); }
// Unpack a channel without depending on terminal libraries.
static int channel(Color color, int shift) { return (static_cast<int>(color) >> shift) & 255; }
// Mix in sRGB, matching the approved preview's shade construction.
static Color blend(Color first, Color second, double share) {
    return rgb_color(static_cast<int>(std::nearbyint(channel(first,16)*(1-share)+channel(second,16)*share)),
        static_cast<int>(std::nearbyint(channel(first,8)*(1-share)+channel(second,8)*share)),
        static_cast<int>(std::nearbyint(channel(first,0)*(1-share)+channel(second,0)*share)));
}
// Relative luminance supplies the preview's readability measure.
static double light(Color color) {
    const auto linear = [](int value) { const double scaled=value/255.0; return scaled<=0.04045 ? scaled/12.92 : std::pow((scaled+.055)/1.055,2.4); };
    return .2126*linear(channel(color,16))+.7152*linear(channel(color,8))+.0722*linear(channel(color,0));
}
// Contrast is independent of which colour is lighter.
static double contrast(Color first, Color second) { return (std::max(light(first),light(second))+.05)/(std::min(light(first),light(second))+.05); }
// Move an ink toward the more readable endpoint in the preview's twenty steps.
static Color readable(Color ink, Color back, double least=4.5) {
    const auto white=rgb_color(255,255,255), black=rgb_color(0,0,0);
    const auto goal=contrast(white,back)>contrast(black,back)?white:black;
    for(int step=0;step<=20;++step) { const auto tried=blend(ink,goal,step/20.0); if(contrast(tried,back)>=least) return tried; }
    return goal;
}
// Surface lettering follows the preview, including white lettering on strong blues.
static Color surface_ink(Color text, Color back) {
    const auto white=rgb_color(255,255,255);
    if(light(back)>.1 && light(back)<.5 && contrast(white,back)>=3.6) return white;
    return readable(contrast(text,back)>=4.5?text:back,back,9);
}
// Name the part being read or changed instead of its number.
static PartColor& part_of(Palette& palette, ColorPart part) { return palette.parts[static_cast<size_t>(part)]; }
// Derive all editable parts together so new schemes need only one data row.
static Palette derived_scheme(int scheme) {
    const auto& base=schemes[scheme].base;
    const auto get=[&](size_t part) { return static_cast<Color>(0x1000000+base[part]); };
    const auto page=get(Page), text=readable(get(PageText),page,std::string_view(schemes[scheme].name).find("Solarized")==0?4.5:7), accent=get(Accent);
    Palette palette{}; palette.scheme=scheme;
    const auto surface=[&](ColorPart part, Color back) { palette.parts[static_cast<size_t>(part)]={surface_ink(text,back),back}; };
    surface(ColorPart::Text,page); part_of(palette,ColorPart::Text).foreground=text;
    surface(ColorPart::Frame,get(TitleBack)); surface(ColorPart::Ribbon,get(RibbonBack));
    surface(ColorPart::Ruler,blend(page,text,.14));
    part_of(palette,ColorPart::Ruler).foreground=readable(blend(text,page,.25),part_of(palette,ColorPart::Ruler).background); surface(ColorPart::Menu,get(Bar));
    surface(ColorPart::MenuHighlight,accent); surface(ColorPart::MenuLetter,get(Bar));
    part_of(palette,ColorPart::MenuLetter).foreground=readable(get(Letter),get(Bar),3.2);
    surface(ColorPart::Status,get(Bar)); surface(ColorPart::Message,get(TitleBack));
    surface(ColorPart::Dialog,get(Panel)); surface(ColorPart::Field,get(FieldBack));
    surface(ColorPart::DialogHighlight,accent); surface(ColorPart::HighlightedLetter,accent);
    part_of(palette,ColorPart::HighlightedLetter).foreground=readable(get(Letter),accent,2.8);
    // Each formatting kind takes a different mix of this scheme's own inks.
    for(size_t part=first_formatting;part<kColorPartCount;++part) {
        const auto ink=part==static_cast<size_t>(ColorPart::Italic)?get(ItalicBase):blend(get(Rule),get(Letter),(part-first_formatting)/11.0);
        auto chosen=readable(ink,page,part<=static_cast<size_t>(ColorPart::SectionBreak)?3:4.5);
        // Closely related source inks still need distinct formatting cues.
        for(int step=1;step<=20;++step) {
            bool duplicate=false;
            for(size_t earlier=first_formatting;earlier<part;++earlier) duplicate=duplicate||palette.parts[earlier].foreground==chosen;
            if(!duplicate) break;
            chosen=readable(blend(ink,text,step/20.0),page,part<=static_cast<size_t>(ColorPart::SectionBreak)?3:4.5);
        }
        palette.parts[part]={chosen,page};
    }
    part_of(palette,ColorPart::Bold).foreground=Color::Inherit; part_of(palette,ColorPart::Underline).foreground=Color::Inherit;
    return palette;
}

// The fixed cube and grey ramp are shared by nearest-colour search and tests.
Color terminal_rgb(int entry) {
    // ANSI defaults are used only for explicit user choices, never palette redefinition.
    constexpr unsigned ansi[]={0x000000,0x800000,0x008000,0x808000,0x000080,0x800080,0x008080,0xc0c0c0,0x808080,0xff0000,0x00ff00,0xffff00,0x0000ff,0xff00ff,0x00ffff,0xffffff};
    if(entry<16) return static_cast<Color>(0x1000000+ansi[std::max(0,entry)]);
    const auto level=[](int value) { return value==0?0:55+40*value; };
    if(entry>=232) { const int grey=8+10*(entry-232); return rgb_color(grey,grey,grey); }
    const int cube=entry-16;
    return rgb_color(level(cube/36),level(cube/6%6),level(cube%6));
}
// Convert explicit DOS choices before mixing them with exact scheme colours.
static Color exact_color(Color color) { return static_cast<int>(color)>=0x1000000?color:terminal_rgb(shade_index(color,256)); }
// Expose the same luminance calculation used by readability rules.
double color_contrast(Color first, Color second) { return contrast(first,second); }
// Quantisation is a display operation; saved exact colours remain untouched.
Palette terminal_palette(const Palette& palette) {
    if(palette.scheme<4) return palette;
    auto reduced=palette;
    std::array<int,4> occupied{};
    const std::array<ColorPart,4> surfaces={ColorPart::Text,ColorPart::Dialog,ColorPart::Field,ColorPart::DialogHighlight};
    for(size_t surface=0;surface<surfaces.size();++surface) {
        const auto original=exact_color(effective_color(palette,surfaces[surface]).background);
        int nearest=shade_index(original,256);
        // When surfaces merge, choose the closest unused fixed shade.
        long best_distance=1000000;
        for(int candidate=16;candidate<256;++candidate) {
            // A field may match the page, as white fields do in light schemes: the
            // dialog lies between them. Every other pair must stay distinct.
            bool taken=false;
            for(size_t earlier=0;earlier<surface;++earlier)
                taken=taken||(occupied[earlier]==candidate && !(surfaces[surface]==ColorPart::Field && surfaces[earlier]==ColorPart::Text));
            if(taken) continue;
            const auto tried=terminal_rgb(candidate);
            long distance=0;
            for(int shift:{16,8,0}) { const long delta=channel(original,shift)-channel(tried,shift); distance+=delta*delta; }
            if(distance<best_distance) { nearest=candidate; best_distance=distance; }
        }
        occupied[surface]=nearest;
        reduced.parts[static_cast<size_t>(surfaces[surface])].background=terminal_rgb(nearest);
    }
    reduced.parts[static_cast<size_t>(ColorPart::MenuHighlight)].background=part_of(reduced,ColorPart::DialogHighlight).background;
    std::vector<int> formatting_inks; // Prevent adjacent decoration cues collapsing after reduction.
    for(size_t part=0;part<kColorPartCount;++part) {
        auto chosen=effective_color(reduced,static_cast<ColorPart>(part));
        chosen.background=terminal_rgb(shade_index(chosen.background,256));
        // Quantisation may lower contrast; keep text readable on its final surface.
        const double minimum=part==static_cast<size_t>(ColorPart::MenuLetter)||part==static_cast<size_t>(ColorPart::HighlightedLetter)?2.8:part>=first_formatting&&part<=static_cast<size_t>(ColorPart::SectionBreak)?3:4.5;
        const auto original=exact_color(chosen.foreground);
        Color ink=terminal_rgb(shade_index(original,256));
        for(int step=0;step<=20 && contrast(ink,chosen.background)<minimum;++step)
            ink=terminal_rgb(shade_index(readable(original,chosen.background,minimum+step*.1),256));
        if(part>=first_formatting && part<=static_cast<size_t>(ColorPart::Combination)) {
            long best_distance=1000000;
            for(int candidate=16;candidate<256;++candidate) {
                if(std::find(formatting_inks.begin(),formatting_inks.end(),candidate)!=formatting_inks.end()) continue;
                const auto tried=terminal_rgb(candidate);
                if(contrast(tried,chosen.background)<minimum) continue;
                long distance=0;
                for(int shift:{16,8,0}) { const long delta=channel(original,shift)-channel(tried,shift); distance+=delta*delta; }
                if(distance<best_distance) { ink=tried; best_distance=distance; }
            }
            formatting_inks.push_back(shade_index(ink,256));
        }
        chosen.foreground=ink;
        reduced.parts[part]=chosen;
    }
    return reduced;
}

// Historic schemes retain their approved furniture; new schemes share preview rules.
Color scheme_shade(const Palette& palette, Color shade) {
    if(palette.scheme==0) return shade;
    const auto& base=schemes[palette.scheme].base;
    const auto get=[&](size_t part) { return static_cast<Color>(0x1000000+base[part]); };
    const auto panel=exact_color(effective_color(palette,ColorPart::Dialog).background);
    const auto ink=exact_color(effective_color(palette,ColorPart::Dialog).foreground);
    const auto field=exact_color(effective_color(palette,ColorPart::Field).background);
    const auto white=rgb_color(255,255,255), black=rgb_color(0,0,0);
    switch(shade) {
        case Color::EdgeLight: return blend(panel,white,light(panel)<.2?.18:.8);
        case Color::EdgeDark: return blend(panel,black,.5);
        case Color::ButtonGrey: return blend(panel,ink,.22);
        case Color::InkBlack: return surface_ink(get(PageText),blend(panel,ink,.22));
        case Color::ControlGrey: return blend(panel,ink,.12);
        case Color::TrackGrey: return blend(get(Page),get(PageText),.14);
        case Color::ShadowBack: return blend(get(Page),black,light(get(Page))<.2?.62:.38);
        case Color::ShadowInk: return blend(blend(get(PageText),get(Page),.45),black,light(get(Page))<.2?.62:.38);
        case Color::Yellow: return readable(get(Icon),field,3);
        case Color::AccentBlue: return readable(get(Accent),field);
        default: return shade;
    }
}

Color paragraph_shade_color(const Palette& palette, unsigned percent) {
    // Two steps are enough to tell light from heavy shading and keep text readable.
    constexpr unsigned heavy_percent = 30;
    const double share = percent > heavy_percent ? .32 : .18;
    const auto page = effective_color(palette, ColorPart::Text);
    const auto back = exact_color(page.background);
    const auto wanted = blend(back, exact_color(page.foreground), share);
    const int page_entry = shade_index(back, 256);
    int nearest = page_entry;
    long best_distance = 1000000;
    // Entries below 16 can be redefined by the user, so they are never used.
    for (int candidate = 16; candidate < 256; ++candidate) {
        const auto tried = terminal_rgb(candidate);
        if (tried == terminal_rgb(page_entry)) continue;
        long distance = 0;
        for (int shift : {16, 8, 0}) {
            const long difference = channel(wanted, shift) - channel(tried, shift);
            distance += difference * difference;
        }
        if (distance < best_distance) {
            nearest = candidate;
            best_distance = distance;
        }
    }
    return terminal_rgb(nearest);
}

// Shadows mix the covered ink into its own background before dimming both.
PartColor shadow_colors(PartColor covered, bool dark_page) {
    const double depth=dark_page?.62:.38;
    const auto black=rgb_color(0,0,0);
    return {blend(blend(covered.foreground,covered.background,.45),black,depth),blend(covered.background,black,depth)};
}

// Soft and accent lettering belongs to its surface, independently of edge and shadow shades.
std::array<PartColor,5> scheme_tints(const Palette& palette) {
    const auto field=effective_color(palette,ColorPart::Field);
    const auto panel=effective_color(palette,ColorPart::Dialog);
    const auto menu=effective_color(palette,ColorPart::Menu);
    if(palette.scheme==0) return {{{Color::ShadowInk,field.background},{Color::Yellow,field.background},
        {Color::AccentBlue,field.background},{Color::AccentBlue,panel.background},{Color::EdgeDark,menu.background}}};
    const auto& base=schemes[palette.scheme].base;
    const auto accent=static_cast<Color>(0x1000000+base[Accent]);
    const auto icon=static_cast<Color>(0x1000000+base[Icon]);
    return {{{readable(blend(exact_color(field.foreground),exact_color(field.background),.4),exact_color(field.background)),field.background},
        {readable(icon,exact_color(field.background),3),field.background},
        {readable(accent,exact_color(field.background)),field.background},
        {readable(accent,exact_color(panel.background)),panel.background},
        {readable(blend(exact_color(menu.foreground),exact_color(menu.background),.4),exact_color(menu.background)),menu.background}}};
}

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
            if (value == scheme_name(scheme) || (scheme == 1 && value == "Blue") || (scheme < 4 && value == names[scheme])) { settings.palette = color_scheme(static_cast<ColorScheme>(scheme)); explicit_scheme = true; }
    }
    // A newer scheme is retained verbatim until the user selects another baseline.
    if (!explicit_scheme) for (const auto& stored : settings.lines) {
        const auto content=std::string_view(stored).substr(0,stored.find('#'));
        const auto equals=content.find('=');
        if(equals!=std::string_view::npos && trimmed(content.substr(0,equals))=="color_scheme") {
            settings.unknown_scheme=std::string(trimmed(content.substr(equals+1)));
            settings.palette=color_scheme(ColorScheme::Platen); explicit_scheme=true;
        }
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
                if ((text_color_only(part) && separator == std::string_view::npos) || !text_color_only(part))
                    chosen.foreground = static_cast<Color>(foreground_index);
                for (int background_index = 0; background_index <= static_cast<int>(Color::ItalicInk); ++background_index)
                    if (!text_color_only(part) && background == color_name(static_cast<Color>(background_index)))
                        chosen = {static_cast<Color>(foreground_index), static_cast<Color>(background_index)};
            }
            if ((part == ColorPart::Bold || part == ColorPart::Underline) && value == "same as document text")
                chosen.foreground = Color::Inherit;
            // Exact custom backgrounds need a file spelling independent of scheme ink names.
            const auto packed=[](std::string_view value, Color fallback) {
                if(value.size()!=10 || value.substr(0,4)!="rgb:") return fallback;
                unsigned result=0;
                for(char digit:value.substr(4)) {
                    const auto place=std::string_view("0123456789abcdef").find(digit);
                    if(place==std::string_view::npos) return fallback;
                    result=result*16+static_cast<unsigned>(place);
                }
                return static_cast<Color>(0x1000000+result);
            };
            chosen.foreground=packed(foreground,chosen.foreground);
            chosen.background=packed(background,chosen.background);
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
    const auto baseline = color_scheme(static_cast<ColorScheme>(base));
    output += "color_scheme = " + (base == 0 && !settings.palette.scheme_selected && !settings.unknown_scheme.empty() ? settings.unknown_scheme : base < 4 ? std::string(std::array<std::string_view,4>{"platen","blue","black","black_and_white"}[base]) : std::string(scheme_name(base))) + "\n";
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
    if (static_cast<int>(color) >= 0x1000000) {
        // One temporary spelling is consumed before the next colour is formatted.
        thread_local char spelling[11];
        std::snprintf(spelling,sizeof(spelling),"rgb:%06x",static_cast<unsigned>(color)&0xffffff);
        return spelling;
    }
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
    if (static_cast<int>(scheme) >= 4) return derived_scheme(static_cast<int>(scheme));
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
    if (static_cast<int>(color)>=0x1000000) {
        int best=0; long best_distance=1000000;
        // Search the fixed cube and grey ramp; terminal ANSI slots are user defined.
        for(int candidate=16;candidate<256;++candidate) {
            const int cube=candidate-16;
            const auto level=[](int value) { return value==0?0:55+40*value; };
            const int red=candidate>=232?8+10*(candidate-232):level(cube/36);
            const int green=candidate>=232?red:level(cube/6%6);
            const int blue=candidate>=232?red:level(cube%6);
            const long distance=(red-channel(color,16))*(red-channel(color,16))+(green-channel(color,8))*(green-channel(color,8))+(blue-channel(color,0))*(blue-channel(color,0));
            if(distance<best_distance) { best=candidate; best_distance=distance; }
        }
        if(available_colors>=256) return best;
        // Basic stand-ins retain the existing bright/base reduction rules.
        return (channel(color,16)>127?1:0)+(channel(color,8)>127?2:0)+(channel(color,0)>127?4:0);
    }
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
