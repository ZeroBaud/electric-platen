#include "core/page_image.hpp"

#include <algorithm>
#include <array>
#include <filesystem>

#include "core/utf8.hpp"

namespace ep {
namespace {
constexpr int kColorStep = 51, kColorSteps = 6; // 0, 51, 102, 153, 204 and 255.

// Which ways a box-drawing character's lines go from its middle, and how they look.
struct Stroke { bool left, right, up, down; enum { Thin, Thick, Double } look; };
std::optional<Stroke> stroke_of(char32_t letter) {
    static const std::u32string thin = U"─│┌┐└┘┬┴", thick = U"━┃┏┓┗┛┳┻", twofold = U"═║╔╗╚╝╤╧";
    static constexpr std::array<std::array<bool, 4>, 8> ways{{{true, true, false, false}, {false, false, true, true},
        {false, true, false, true}, {true, false, false, true}, {false, true, true, false}, {true, false, true, false},
        {true, true, false, true}, {true, true, true, false}}};
    for (const auto& [letters, look] : {std::pair{&thin, Stroke::Thin}, {&thick, Stroke::Thick}, {&twofold, Stroke::Double}})
        if (const auto found = letters->find(letter); found != std::u32string::npos)
            return Stroke{ways[found][0], ways[found][1], ways[found][2], ways[found][3], look};
    return {};
}
}  // namespace

void paint(PageImage& image, int left, int top, int right, int bottom, uint8_t color) {
    left = std::max(left, 0); right = std::min(right, image.width);
    top = std::max(top, 0); bottom = std::min(bottom, image.height);
    if (right <= left) return;
    for (int row = top; row < bottom; ++row)
        std::fill_n(image.dots.begin() + static_cast<std::ptrdiff_t>(row) * image.width + left, right - left, color);
}

uint32_t page_color(int number) {
    if (number < kPageGrays) return static_cast<uint32_t>(number * 17) * 0x010101;
    number -= kPageGrays;
    const auto part = [&](int among) { return static_cast<uint32_t>(number / among % kColorSteps * kColorStep); };
    return part(36) << 16 | part(6) << 8 | part(1);
}

uint8_t nearest_page_color(uint32_t color) {
    const int red = static_cast<int>(color >> 16 & 255), green = static_cast<int>(color >> 8 & 255), blue = static_cast<int>(color & 255);
    const auto step = [](int value) { return (value + kColorStep / 2) / kColorStep; };
    const int gray = ((red + green + blue) / 3 + 8) / 17;
    const auto away = [&](uint32_t other) {
        const auto part = [&](int value, int shift) { const int far = value - static_cast<int>(other >> shift & 255); return far * far; };
        return part(red, 16) + part(green, 8) + part(blue, 0);
    };
    const int colored = kPageGrays + step(red) * 36 + step(green) * 6 + step(blue);
    return static_cast<uint8_t>(away(page_color(gray)) <= away(page_color(colored)) ? gray : colored);
}

int PageArtist::Place::dots(int twips) const {
    return static_cast<int>((static_cast<long long>(twips) * width + paper / 2) / paper);
}

PageArtist::PageArtist(std::string font_folder, const PrinterDescription& printer, PictureFinder pictures) :
    folder_(std::move(font_folder)), printer_(printer), pictures_(std::move(pictures)) {
    shapes(FontShape::Mono, false, false); // Fail now, rather than halfway through a page.
}

LetterShapes& PageArtist::shapes(FontShape shape, bool bold, bool italic) {
    const int number = static_cast<int>(shape) * 4 + bold + italic * 2;
    auto& font = fonts_[number];
    if (!font) {
        static constexpr std::array<const char*, 3> families{"mono", "sans", "serif"};
        const std::string name = std::string(families[static_cast<size_t>(shape)]) + '-' + "rbiz"[bold + italic * 2] + ".ttf";
        font = std::make_unique<LetterShapes>((std::filesystem::path(folder_) / name).string());
    }
    return *font;
}

// `size` and `across` are in 64ths of a dot.
void PageArtist::add_letter(PageImage& image, FontShape shape, bool bold, bool italic, char32_t letter, int size, int across, int baseline, uint8_t color) {
    const int quarter = (across & 63) / 16; // Letters stand on quarters of a dot, which keeps their spacing even.
    const uint64_t kind = static_cast<uint64_t>(size) << 8 | static_cast<uint64_t>(static_cast<int>(shape) * 16 + (bold + italic * 2) * 4 + quarter);
    auto known = letters_.find({kind, letter});
    if (known == letters_.end()) {
        constexpr size_t most = 400000; // Bytes of drawn letters to keep.
        if (letter_dots_ > most) { letters_.clear(); letter_dots_ = 0; }
        known = letters_.emplace(std::pair(kind, letter), shapes(shape, bold, italic).draw(letter, size, quarter * 16)).first;
        letter_dots_ += known->second.ink.size() + 64;
    }
    const auto& drawn = known->second;
    const int left = (across >> 6) + drawn.left, top = baseline + drawn.top;
    for (int down = std::max(0, -top); down < drawn.height && top + down < image.height; ++down) {
        const uint8_t* ink = drawn.ink.data() + static_cast<size_t>(down * drawn.width);
        uint8_t* dots = image.dots.data() + static_cast<std::ptrdiff_t>(top + down) * image.width + left;
        for (int dot = std::max(0, -left); dot < drawn.width && left + dot < image.width; ++dot)
            if (ink[dot] && dots[dot] < kPageGrays) dots[dot] = static_cast<uint8_t>(dots[dot] + ((color - dots[dot]) * ink[dot] + (color < dots[dot] ? -127 : 127)) / 255);
    }
}

void PageArtist::add_run(PageImage& image, const PrintRun& run, const Place& place) {
    // A printer with one kind of letter prints only that, whatever the document asks for.
    const bool typed = run.advance;
    const auto shape = typed ? FontShape::Mono : printer_.font_for(run.look.font).shape;
    const int half_points = typed ? 24 : run.look.half_points;
    const auto fine = [&](int twips) { return static_cast<int>(static_cast<long long>(twips) * 64 * place.width / place.paper); };
    constexpr int baseline_twips = 185; // Below the top of a line 240 high: our own choice, near a typewriter's.
    const int baseline = place.top + place.dots(run.top + baseline_twips - run.look.baseline * 10);
    int across = run.left;
    for (const char32_t letter : run.text) {
        if (letter != U' ')
            add_letter(image, shape, run.look.bold, run.look.italic, letter, fine(half_points * 10), place.left * 64 + fine(across), baseline, kPageBlack);
        across += typed ? run.advance : printer_.letter_width(run.look.font, run.look.bold, run.look.italic, half_points, letter);
    }
    // Lines under and through the letters, in proportion to them.
    const int size = half_points * 10, thick = std::max(1, place.dots(size / (run.look.bold ? 11 : 16)));
    const int left = place.left + place.dots(run.left), right = place.left + place.dots(run.left + run.width);
    const auto rule = [&](int top) { paint(image, left, top, right, top + thick, kPageBlack); };
    if (run.look.underlines) rule(baseline + std::max(1, place.dots(size / 10)));
    if (run.look.underlines > 1) rule(baseline + std::max(1, place.dots(size / 10)) + 2 * thick);
    if (run.look.strike) rule(baseline - place.dots(size / 4));
}

// Borders and rules, drawn as real lines through the middle of their characters' places.
void PageArtist::add_strokes(PageImage& image, const PrintRun& run, const Place& place) {
    // Widths are our own choice: half a point, a point and a half for bold, and four and a half for thick.
    const bool one_rule = run.text.find_first_not_of(run.text.front()) == std::u32string::npos;
    for (size_t index = 0; index < run.text.size(); ++index) {
        const auto stroke = stroke_of(run.text[index]);
        if (!stroke) continue;
        const int pen = std::max(1, place.dots(stroke->look == Stroke::Thick ? 90 : run.look.bold ? 30 : 10));
        const int apart = stroke->look == Stroke::Double ? std::max(1, place.dots(20)) + pen : 0; // Between the two lines.
        int left = run.left + static_cast<int>(index) * run.advance, right = left + run.advance;
        if (one_rule && stroke->left && stroke->right) right = run.left + run.width;
        const int from = place.left + place.dots(left), to = place.left + place.dots(right), middle = place.left + place.dots((left + right) / 2) - pen / 2;
        const int top = place.top + place.dots(run.top), bottom = place.top + place.dots(run.top + kPrintRow), center = place.top + place.dots(run.top + kPrintRow / 2) - pen / 2;
        const bool sideways = stroke->left || stroke->right, upright = stroke->up || stroke->down;
        const int spread = apart / 2;
        // Each of two lines ends where it meets its own partner, so that corners stay open inside.
        for (const int side : apart ? std::vector<int>{-1, 1} : std::vector<int>{0}) {
            if (sideways) {
                const bool joined = upright && !(stroke->left && stroke->right);
                const int turn = !joined || !side ? 0 : ((stroke->down ? side < 0 : side > 0) ? 1 : -1) * (stroke->right ? -1 : 1) * spread;
                const int row = center + side * spread;
                paint(image, stroke->left ? from : middle + turn, row, stroke->right ? to : middle + turn + pen, row + pen, kPageBlack);
            }
            const bool crosses = sideways && stroke->left && stroke->right;
            if (upright && !(crosses && side > 0)) { // The columns' lines that join a double frame are single.
                const bool joined = sideways && !crosses;
                const int turn = !joined || !side ? 0 : ((stroke->right ? side < 0 : side > 0) ? 1 : -1) * (stroke->down ? -1 : 1) * spread;
                const int column = middle + (crosses ? 0 : side * spread);
                const int start = crosses && apart ? (stroke->down ? spread : -spread) : turn;
                paint(image, column, stroke->up ? top : center + start, column + pen, stroke->down ? bottom : center + start + pen, kPageBlack);
            }
        }
        if (one_rule && stroke->left && stroke->right) break;
    }
}

// Each dot shows the average of the picture's dots that it covers.
void PageArtist::add_picture(PageImage& image, const PrintPicture& slice, const Place& place) {
    const auto* picture = pictures_ ? pictures_(slice.name) : nullptr;
    if (!picture || !picture->width || !picture->height) return;
    const int left = place.left + place.dots(slice.left), width = place.left + place.dots(slice.left + slice.width) - left;
    const int start = slice.top - slice.part * kPrintRow; // The whole picture's place.
    const int top = place.top + place.dots(start), height = place.top + place.dots(start + slice.parts * kPrintRow) - top;
    const int slice_top = place.top + place.dots(slice.top), slice_bottom = place.top + place.dots(slice.top + kPrintRow);
    const auto edge = [](int at, int among, int size) { return static_cast<int>(static_cast<long long>(at) * size / among); };
    for (int row = std::max(0, slice_top); row < std::min(slice_bottom, image.height); ++row) {
        const int down = std::min(edge(row - top, height, picture->height), picture->height - 1);
        const int down_end = std::clamp(edge(row - top + 1, height, picture->height), down + 1, picture->height);
        for (int column = std::max(0, left); column < std::min(left + width, image.width); ++column) {
            const int across = std::min(edge(column - left, width, picture->width), picture->width - 1);
            const int across_end = std::clamp(edge(column - left + 1, width, picture->width), across + 1, picture->width);
            uint32_t red = 0, green = 0, blue = 0, count = 0;
            for (int y = down; y < down_end; ++y)
                for (int x = across; x < across_end; ++x, ++count) {
                    const auto color = picture->color(x, y);
                    red += color >> 16 & 255; green += color >> 8 & 255; blue += color & 255;
                }
            image.dots[static_cast<size_t>(row) * static_cast<size_t>(image.width) + static_cast<size_t>(column)] =
                nearest_page_color(red / count << 16 | green / count << 8 | blue / count);
        }
    }
}

void PageArtist::draw(PageImage& image, const PrintedPage& page, int left, int top, int width) {
    const Place place{left, top, width, std::max(1, page.width)};
    paint(image, left, top, left + width, top + place.dots(page.height), kPageWhite);
    for (const auto& shade : page.shades)
        paint(image, left + place.dots(shade.left), top + place.dots(shade.top), left + place.dots(shade.left + shade.width),
             top + place.dots(shade.top + shade.height), static_cast<uint8_t>(kPageWhite - (kPageWhite * std::min(shade.percent, 100U) + 50) / 100));
    for (const auto& run : page.runs) {
        // Letters can reach above and below their line, but not by more than their own size.
        const int reach = std::max(kPrintRow, run.look.half_points * 10) + std::abs(run.look.baseline) * 10;
        if (run.text.empty() || top + place.dots(run.top + kPrintRow + reach) < 0 || top + place.dots(run.top - reach) > image.height) continue;
        if (stroke_of(run.text.front())) add_strokes(image, run, place);
        else add_run(image, run, place);
    }
    for (const auto& slice : page.pictures) add_picture(image, slice, place); // Over the boxes that stand for them.
}

int PageArtist::write(PageImage& image, const std::string& words, int left, int baseline, int size, uint8_t color, bool bold) {
    int across = left * 64;
    for (const char32_t letter : from_utf8(words)) {
        add_letter(image, FontShape::Mono, bold, false, letter, size * 64, across, baseline, color);
        across += size * 64 * 3 / 5; // Every letter of this font is six tenths of its size wide.
    }
    return across / 64;
}

}  // namespace ep
