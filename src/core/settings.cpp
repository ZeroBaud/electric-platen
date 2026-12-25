#include "core/settings.hpp"

#include <algorithm>
#include <array>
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
constexpr std::array<SettingName, 16> kSettingNames = {{
    {"splash_screen", &ViewSettings::splash_screen},
    {"mouse", &ViewSettings::mouse},
    {"layout", &ViewSettings::layout}, {"printed_breaks", &ViewSettings::printed_breaks},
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
// Mix two channels as whole numbers: `parts` of `whole` come from the second.
// Rounds to nearest, choosing the even value at ties, as the approved preview did.
static int mixed_channel(int first, int second, int parts, int whole) {
    const int sum = first * (whole - parts) + second * parts;
    const int lower = sum / whole, twice_rest = 2 * (sum % whole);
    return lower + (twice_rest > whole || (twice_rest == whole && lower % 2 != 0));
}
// Mix in sRGB, matching the approved preview's shade construction. Shares are
// hundredths unless another whole is given: a 386 often has no maths chip, so
// nothing in the program uses decimals.
static Color blend(Color first, Color second, int parts, int whole = 100) {
    return rgb_color(mixed_channel(channel(first, 16), channel(second, 16), parts, whole),
        mixed_channel(channel(first, 8), channel(second, 8), parts, whole),
        mixed_channel(channel(first, 0), channel(second, 0), parts, whole));
}
// Linear light of each sRGB channel value in millionths, from the WCAG 2
// relative-luminance formula: v/12.92, or ((v+0.055)/1.055)^2.4 above 0.04045.
constexpr int linear_light[256] = {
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
constexpr int light_scale = 1000000;
constexpr int light_offset = light_scale / 20; // The formula's 0.05 for stray room light.
// Relative luminance in millionths supplies the preview's readability measure.
static int light(Color color) {
    // The formula's weights, .2126, .7152 and .0722.
    const int red = linear_light[channel(color, 16)], green = linear_light[channel(color, 8)], blue = linear_light[channel(color, 0)];
    return static_cast<int>((static_cast<long long>(red) * 2126 + static_cast<long long>(green) * 7152 + static_cast<long long>(blue) * 722) / 10000);
}
// Contrast in hundredths, rounded down: 450 or more means at least 4.5 to 1.
// It is independent of which colour is lighter.
static int contrast(Color first, Color second) {
    const int one = light(first) + light_offset, other = light(second) + light_offset;
    return std::max(one, other) * 100 / std::min(one, other);
}
// Move an ink toward the more readable endpoint in the preview's twenty steps.
static Color readable(Color ink, Color back, int least = 450) {
    constexpr int steps = 20;
    const auto white = rgb_color(255, 255, 255), black = rgb_color(0, 0, 0);
    // White and black read equally well where (light + .05) squared is 1.05 * .05, at .179129.
    constexpr int equal_light = 179129;
    const auto goal = light(back) < equal_light ? white : black;
    for (int step = 0; step <= steps; ++step) {
        const auto tried = blend(ink, goal, step, steps);
        if (contrast(tried, back) >= least) return tried;
    }
    return goal;
}
// Surface lettering follows the preview, including white lettering on strong blues.
static Color surface_ink(Color text, Color back) {
    const auto white=rgb_color(255,255,255);
    if(light(back)>light_scale/10 && light(back)<light_scale/2 && contrast(white,back)>=360) return white;
    return readable(contrast(text,back)>=450?text:back,back,900);
}
// Name the part being read or changed instead of its number.
static PartColor& part_of(Palette& palette, ColorPart part) { return palette.parts[static_cast<size_t>(part)]; }
static Color exact_color(Color color);
// Squared distance between two exact colours.
static long color_distance(Color first, Color second) {
    long distance=0;
    for(int shift:{16,8,0}) { const long delta=channel(first,shift)-channel(second,shift); distance+=delta*delta; }
    return distance;
}
// A DOS colour screen cannot underline, and shows bold only as a brighter standard
// colour, so there both need an ink of their own. Elsewhere this changes nothing.
static void color_dos_emphasis([[maybe_unused]] Palette& palette, [[maybe_unused]] std::initializer_list<Color> accents) {
#if defined(__MSDOS__) || defined(__DJGPP__)
    constexpr long clearly_different=9000; // Squared distance at which two inks look different.
    const auto text=effective_color(palette,ColorPart::Text);
    const auto page=exact_color(text.background), ink=exact_color(text.foreground);
    std::vector<Color> taken={ink,exact_color(effective_color(palette,ColorPart::Italic).foreground)};
    // Pure white or black comes first, as bold looked in the programs of the time.
    std::vector<Color> candidates={light(page)<light_scale/5?rgb_color(255,255,255):rgb_color(0,0,0)};
    candidates.insert(candidates.end(),accents);
    for(const auto part:{ColorPart::Bold,ColorPart::Underline}) {
        Color best=ink; long best_distance=-1;
        for(const auto candidate:candidates) {
            const auto tried=readable(candidate,page);
            long nearest=clearly_different;
            for(const auto other:taken) nearest=std::min(nearest,color_distance(tried,other));
            if(nearest>best_distance) { best=tried; best_distance=nearest; }
        }
        part_of(palette,part).foreground=best;
        taken.push_back(best);
    }
#endif
}
// Derive all editable parts together so new schemes need only one data row.
static Palette derived_scheme(int scheme) {
    const auto& base=schemes[scheme].base;
    const auto get=[&](size_t part) { return static_cast<Color>(0x1000000+base[part]); };
    const auto page=get(Page), text=readable(get(PageText),page,std::string_view(schemes[scheme].name).find("Solarized")==0?450:700), accent=get(Accent);
    Palette palette{}; palette.scheme=scheme;
    const auto surface=[&](ColorPart part, Color back) { palette.parts[static_cast<size_t>(part)]={surface_ink(text,back),back}; };
    surface(ColorPart::Text,page); part_of(palette,ColorPart::Text).foreground=text;
    surface(ColorPart::Frame,get(TitleBack)); surface(ColorPart::Ribbon,get(RibbonBack));
    surface(ColorPart::Ruler,blend(page,text,14));
    part_of(palette,ColorPart::Ruler).foreground=readable(blend(text,page,25),part_of(palette,ColorPart::Ruler).background); surface(ColorPart::Menu,get(Bar));
    // A menu as blue as its highlight would hide which line is chosen.
    constexpr int darker=45; // hundredths of black
    surface(ColorPart::MenuHighlight,get(Bar)==accent?blend(accent,rgb_color(0,0,0),darker):accent); surface(ColorPart::MenuLetter,get(Bar));
    part_of(palette,ColorPart::MenuLetter).foreground=readable(get(Letter),get(Bar),320);
    surface(ColorPart::Status,get(Bar)); surface(ColorPart::Message,get(TitleBack));
    surface(ColorPart::Dialog,get(Panel)); surface(ColorPart::Field,get(FieldBack));
    surface(ColorPart::DialogHighlight,accent); surface(ColorPart::HighlightedLetter,accent);
    part_of(palette,ColorPart::HighlightedLetter).foreground=readable(get(Letter),accent,280);
    // Each formatting kind takes a different mix of this scheme's own inks.
    for(size_t part=first_formatting;part<kColorPartCount;++part) {
        const auto ink=part==static_cast<size_t>(ColorPart::Italic)?get(ItalicBase):blend(get(Rule),get(Letter),static_cast<int>(part-first_formatting),11);
        auto chosen=readable(ink,page,part<=static_cast<size_t>(ColorPart::SectionBreak)?300:450);
        // Closely related source inks still need distinct formatting cues.
        for(int step=1;step<=20;++step) {
            bool duplicate=false;
            for(size_t earlier=first_formatting;earlier<part;++earlier) duplicate=duplicate||palette.parts[earlier].foreground==chosen;
            if(!duplicate) break;
            chosen=readable(blend(ink,text,step,20),page,part<=static_cast<size_t>(ColorPart::SectionBreak)?300:450);
        }
        palette.parts[part]={chosen,page};
    }
    part_of(palette,ColorPart::Bold).foreground=Color::Inherit; part_of(palette,ColorPart::Underline).foreground=Color::Inherit;
    color_dos_emphasis(palette,{get(Icon),get(Letter),accent});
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
int color_contrast(Color first, Color second) { return contrast(first,second); }
// Derive paper, inks and mechanical shading without terminal dependencies.
std::array<PartColor, 13> splash_colors(const Palette& palette) {
    const auto baseline = color_scheme(static_cast<ColorScheme>(palette.scheme));
    // Unchanged parts retain the drawing's base colours; edits use the saved choices.
    const auto base = [&](ColorPart part, SchemeBase slot, bool foreground = false) {
        const auto chosen = effective_color(palette, part);
        const auto original = effective_color(baseline, part);
        const auto value = foreground ? chosen.foreground : chosen.background;
        if (value != (foreground ? original.foreground : original.background)) return exact_color(value);
        return static_cast<Color>(0x1000000 + schemes[palette.scheme].base[slot]);
    };
    const auto page = base(ColorPart::Text, Page);
    const auto text = base(ColorPart::Text, PageText, true);
    const auto white = rgb_color(255, 255, 255);
    const auto black = rgb_color(0, 0, 0);
    auto paper = light(text) > light(page) ? text : page;
    const auto ink = light(text) > light(page) ? page : text;
    if (light(paper) < light_scale * 3 / 10) paper = blend(paper, white, 40);
    const auto desk = light(page) < light_scale * 3 / 10 ? page : blend(page, text, 30);
    const auto accent = base(ColorPart::DialogHighlight, Accent);
    const auto ribbon = base(ColorPart::Ribbon, RibbonBack);
    const auto strip = light(ribbon) < light_scale * 3 / 10 ? ribbon : base(ColorPart::Frame, TitleBack);
    const auto roller = light(page) > light_scale / 50 || channel(page, 0) > 100 ? rgb_color(58, 58, 58) : rgb_color(78, 78, 78);
    // The desk's ink is for the legal lines under the roller in the About picture.
    return {{{readable(text, desk), desk}, {readable(ink, paper, 900), paper},
        {readable(accent, paper, accent == text ? 270 : 400), paper}, {readable(blend(ink, paper, 35), paper), paper},
        {blend(desk, black, 55), blend(desk, black, 55)},
        {roller, blend(roller, white, 35)}, {roller, roller}, {roller, blend(roller, black, 45)},
        {roller, blend(roller, white, 55)}, {roller, blend(roller, white, 25)}, {roller, blend(roller, black, 20)},
        {readable(blend(strip, white, 60), strip, 350), strip},
        {readable(base(ColorPart::Italic, ItalicBase, true), strip), strip}}};
}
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
    if(effective_color(palette,ColorPart::MenuHighlight).background==effective_color(palette,ColorPart::DialogHighlight).background)
        reduced.parts[static_cast<size_t>(ColorPart::MenuHighlight)].background=part_of(reduced,ColorPart::DialogHighlight).background;
    std::vector<int> formatting_inks; // Prevent adjacent decoration cues collapsing after reduction.
    for(size_t part=0;part<kColorPartCount;++part) {
        auto chosen=effective_color(reduced,static_cast<ColorPart>(part));
        chosen.background=terminal_rgb(shade_index(chosen.background,256));
        // Quantisation may lower contrast; keep text readable on its final surface.
        const int minimum=part==static_cast<size_t>(ColorPart::MenuLetter)||part==static_cast<size_t>(ColorPart::HighlightedLetter)?280:part>=first_formatting&&part<=static_cast<size_t>(ColorPart::SectionBreak)?300:450;
        const auto original=exact_color(chosen.foreground);
        Color ink=terminal_rgb(shade_index(original,256));
        for(int step=0;step<=20 && contrast(ink,chosen.background)<minimum;++step)
            ink=terminal_rgb(shade_index(readable(original,chosen.background,minimum+step*10),256));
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
        case Color::EdgeLight: return blend(panel,white,light(panel)<light_scale/5?18:80);
        case Color::EdgeDark: return blend(panel,black,50);
        case Color::ButtonGrey: return blend(panel,ink,22);
        case Color::InkBlack: return surface_ink(get(PageText),blend(panel,ink,22));
        case Color::ControlGrey: return blend(panel,ink,12);
        case Color::TrackGrey: return blend(get(Page),get(PageText),14);
        case Color::ShadowBack: return blend(get(Page),black,light(get(Page))<light_scale/5?62:38);
        case Color::ShadowInk: return blend(blend(get(PageText),get(Page),45),black,light(get(Page))<light_scale/5?62:38);
        case Color::Yellow: return readable(get(Icon),field,300);
        case Color::AccentBlue: return readable(get(Accent),field);
        default: return shade;
    }
}

Color paragraph_shade_color(const Palette& palette, unsigned percent) {
    // Two steps are enough to tell light from heavy shading and keep text readable.
    constexpr unsigned heavy_percent = 30;
    const int share = percent > heavy_percent ? 32 : 18; // hundredths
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
    const int depth=dark_page?62:38; // hundredths of black
    const auto black=rgb_color(0,0,0);
    return {blend(blend(covered.foreground,covered.background,45),black,depth),blend(covered.background,black,depth)};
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
    return {{{readable(blend(exact_color(field.foreground),exact_color(field.background),40),exact_color(field.background)),field.background},
        {readable(icon,exact_color(field.background),300),field.background},
        {readable(accent,exact_color(field.background)),field.background},
        {readable(accent,exact_color(panel.background)),panel.background},
        {readable(blend(exact_color(menu.foreground),exact_color(menu.background),40),exact_color(menu.background)),menu.background}}};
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

// Choices kept as the words themselves. An empty one isn't written.
static constexpr std::array<std::pair<std::string_view, std::string SettingsFile::*>, 2> kNamedChoices{{
    {"printer", &SettingsFile::printer}, {"preview_screen", &SettingsFile::preview_screen}}};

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
        for (const auto& [name, member] : kNamedChoices)
            if (legacy_equals != std::string_view::npos && trimmed(legacy_content.substr(0, legacy_equals)) == name)
                settings.*member = std::string(trimmed(legacy_content.substr(legacy_equals + 1)));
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
    std::array<bool, kNamedChoices.size()> named{}; // Choices already written.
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
        const auto choice = std::find_if(kNamedChoices.begin(), kNamedChoices.end(), [&](const auto& known) { return known.first == name; });
        if (choice != kNamedChoices.end()) {
            const auto comment = line.find('#');
            auto& written_before = named[static_cast<size_t>(choice - kNamedChoices.begin())];
            const auto& value = settings.*(choice->second);
            if (!written_before && !value.empty()) output += std::string(name) + " = " + value + (comment != std::string::npos ? " " + line.substr(comment) : "") + "\n";
            written_before = true;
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
    for (size_t index = 0; index < kNamedChoices.size(); ++index) {
        const auto& [name, member] = kNamedChoices[index];
        if (!named[index] && !(settings.*member).empty()) output += std::string(name) + " = " + settings.*member + "\n";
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
        color_dos_emphasis(palette, {rgb_color(255, 215, 95), rgb_color(95, 215, 255), rgb_color(95, 255, 175)});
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
ScreenColors standard_screen_colors() {
    ScreenColors screen;
    // VGA shows dark yellow as brown and has brighter bright colours than xterm's list.
    constexpr unsigned standard[]={0x000000,0xaa0000,0x00aa00,0xaa5500,0x0000aa,0xaa00aa,0x00aaaa,0xaaaaaa,
        0x555555,0xff5555,0x55ff55,0xffff55,0x5555ff,0xff55ff,0x55ffff,0xffffff};
    for(size_t index=0;index<screen.size();++index) screen[index]=static_cast<Color>(0x1000000+standard[index]);
    return screen;
}
std::vector<UsedColors> used_colors(const Palette& palette) {
    // Weights follow the share of a usual screen: the page and its text first,
    // bars and boxes next, then letters, rules and formatting.
    constexpr int page_weight=100, text_weight=60, bar_weight=35, ink_weight=20, detail_weight=8;
    std::vector<UsedColors> used;
    for(size_t index=0;index<kColorPartCount;++index) {
        const auto part=static_cast<ColorPart>(index);
        const auto chosen=effective_color(palette,part);
        const bool formatting=index>=first_formatting;
        used.push_back({{exact_color(chosen.foreground),exact_color(chosen.background)},
            part==ColorPart::Text?text_weight:formatting?detail_weight*2:ink_weight,
            part==ColorPart::Text?page_weight:formatting?0:bar_weight});
    }
    const auto panel=effective_color(palette,ColorPart::Dialog).background;
    const auto shade=[&](Color name) { return exact_color(scheme_shade(palette,name)); };
    used.push_back({{shade(Color::EdgeLight),exact_color(panel)},detail_weight,0});
    used.push_back({{shade(Color::EdgeDark),exact_color(panel)},detail_weight,0});
    used.push_back({{shade(Color::ShadowInk),shade(Color::ShadowBack)},detail_weight,ink_weight});
    used.push_back({{shade(Color::InkBlack),shade(Color::ButtonGrey)},detail_weight,ink_weight});
    for(const auto& tint:scheme_tints(palette))
        used.push_back({{exact_color(tint.foreground),exact_color(tint.background)},detail_weight,0});
    return used;
}
ScreenColors choose_screen_colors(const Palette& palette) {
    std::vector<Color> surfaces;
    for(const auto part:{ColorPart::Text,ColorPart::Dialog,ColorPart::DialogHighlight,ColorPart::MenuHighlight,ColorPart::Menu})
        surfaces.push_back(exact_color(effective_color(palette,part).background));
    return choose_screen_colors(used_colors(palette),surfaces);
}
// One attempt at merging down to sixteen, by weight and distance alone.
static ScreenColors merge_colors(const std::vector<UsedColors>& used, const std::vector<Color>& kept_apart) {
    struct Candidate { Color color; int weight; bool merged; };
    std::vector<Candidate> candidates;
    const auto place_of=[&](Color color, int weight) {
        for(size_t place=0;place<candidates.size();++place)
            if(candidates[place].color==color) { candidates[place].weight+=weight; return place; }
        candidates.push_back({color,weight,false});
        return candidates.size()-1;
    };
    std::vector<std::pair<size_t,size_t>> together; // Text and surface of each combination.
    for(const auto& entry:used) {
        const size_t ink=place_of(entry.colors.foreground,entry.ink_weight);
        together.push_back({ink,place_of(entry.colors.background,entry.surface_weight)});
    }
    std::vector<size_t> surfaces;
    for(const auto color:kept_apart) surfaces.push_back(place_of(color,0));
    const size_t count=candidates.size();
    std::vector<unsigned char> apart(count*count,0);
    const auto keep_apart=[&](size_t first, size_t second) { if(first!=second) apart[first*count+second]=apart[second*count+first]=1; };
    constexpr int faint=150; // Edges and shadows below this contrast may melt into their surface.
    for(const auto& [ink,surface]:together)
        if(contrast(candidates[ink].color,candidates[surface].color)>=faint) keep_apart(ink,surface);
    for(const auto first:surfaces) for(const auto second:surfaces) keep_apart(first,second);
    // Distances never change, so they are worked out once: this must be quick on a 386.
    std::vector<long> distances(count*count,0);
    for(size_t first=0;first<count;++first)
        for(size_t second=first+1;second<count;++second)
            distances[first*count+second]=color_distance(candidates[first].color,candidates[second].color);
    size_t remaining=count;
    while(remaining>kScreenColorCount) {
        size_t best_first=count, best_second=count;
        long long best_cost=0;
        // Without a pair that may merge, the second round ignores what should stay apart.
        for(int round=0;round<2 && best_first==count;++round)
            for(size_t first=0;first<count;++first) {
                if(candidates[first].merged) continue;
                for(size_t second=first+1;second<count;++second) {
                    if(candidates[second].merged || (!round && apart[first*count+second])) continue;
                    const long long cost=static_cast<long long>(distances[first*count+second])*(1+std::min(candidates[first].weight,candidates[second].weight));
                    if(best_first==count || cost<best_cost) { best_first=first; best_second=second; best_cost=cost; }
                }
            }
        // The colour used more survives exactly; the other one is shown as it.
        const bool first_stays=candidates[best_first].weight>=candidates[best_second].weight;
        const size_t stays=first_stays?best_first:best_second, goes=first_stays?best_second:best_first;
        candidates[stays].weight+=candidates[goes].weight;
        candidates[goes].merged=true;
        for(size_t other=0;other<count;++other) if(apart[goes*count+other]) keep_apart(stays,other);
        --remaining;
    }
    ScreenColors screen=standard_screen_colors();
    size_t number=0;
    for(const auto& candidate:candidates) if(!candidate.merged) screen[number++]=candidate.color;
    // The monitor's border shows colour zero, so that is the darkest one.
    std::swap(screen[0],*std::min_element(screen.begin(),screen.end(),[](Color first, Color second) { return light(first)<light(second); }));
    return screen;
}
ScreenColors choose_screen_colors(const std::vector<UsedColors>& used, const std::vector<Color>& kept_apart) {
    auto weighed=used;
    auto screen=merge_colors(weighed,kept_apart);
    // Colours are later looked up by nearness, which can still bring two together.
    // Whatever suffered counts for more in the next attempt.
    constexpr int attempts=8, more=6, readable_text=450;
    for(int attempt=1;attempt<attempts;++attempt) {
        bool good=true;
        for(auto& entry:weighed) {
            const auto [ink,surface]=screen_color_numbers(screen,entry.colors);
            const int needed=std::min(readable_text,contrast(entry.colors.foreground,entry.colors.background));
            if(contrast(screen[static_cast<size_t>(ink)],screen[static_cast<size_t>(surface)])>=needed) continue;
            entry.ink_weight=entry.ink_weight*more+1;
            entry.surface_weight=entry.surface_weight*more+1;
            good=false;
        }
        for(const auto first:kept_apart) for(const auto second:kept_apart) {
            if(first==second || screen_color_numbers(screen,{first,first}).second!=screen_color_numbers(screen,{second,second}).second) continue;
            for(auto& entry:weighed)
                if(entry.colors.background==first || entry.colors.background==second) entry.surface_weight=entry.surface_weight*more+1;
            good=false;
        }
        if(good) break;
        screen=merge_colors(weighed,kept_apart);
    }
    return screen;
}
std::pair<int,int> screen_color_numbers(const ScreenColors& screen, PartColor chosen) {
    // Choices from the PC's own sixteen need no search on a screen showing those.
    const int first=static_cast<int>(chosen.foreground), second=static_cast<int>(chosen.background);
    if(first<static_cast<int>(kScreenColorCount) && second<static_cast<int>(kScreenColorCount) && first!=second &&
        screen==standard_screen_colors()) return {first,second};
    const auto ink=exact_color(chosen.foreground), surface=exact_color(chosen.background);
    size_t surface_number=0;
    for(size_t number=1;number<screen.size();++number)
        if(color_distance(screen[number],surface)<color_distance(screen[surface_number],surface)) surface_number=number;
    constexpr int readable_text=450;
    const int needed=std::min(readable_text,contrast(ink,surface));
    size_t ink_number=surface_number, clearest=surface_number;
    long nearest=-1;
    int clearest_contrast=0;
    for(size_t number=0;number<screen.size();++number) {
        const int reached=contrast(screen[number],screen[surface_number]);
        if(reached>clearest_contrast) { clearest=number; clearest_contrast=reached; }
        if(reached<needed) continue;
        const long distance=color_distance(screen[number],ink);
        if(nearest<0 || distance<nearest) { ink_number=number; nearest=distance; }
    }
    return {static_cast<int>(nearest<0?clearest:ink_number),static_cast<int>(surface_number)};
}
bool screen_can_show(const ScreenColors& screen, Color color) {
    constexpr long still_alike=4800; // Squared distance: about 40 of 255 in each of red, green and blue.
    // The PC's idea of a standard colour, which differs a little from a terminal's.
    const auto wanted=static_cast<size_t>(color)<kScreenColorCount?standard_screen_colors()[static_cast<size_t>(color)]:exact_color(color);
    return std::any_of(screen.begin(),screen.end(),[&](Color shown) { return color_distance(shown,wanted)<=still_alike; });
}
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
    const auto shown = [&](Color color) {
        const auto& channels = kVgaRgb[shade_index(color, 16)];
        return rgb_color(channels[0], channels[1], channels[2]);
    };
    return contrast(shown(chosen.foreground), shown(chosen.background)) < 300;
}
}
