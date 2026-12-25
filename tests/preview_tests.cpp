// Pages drawn as pictures, and pictures sent to a terminal.
#include "core/editor.hpp"
#include "core/page_image.hpp"
#include "core/textio.hpp"
#include "ui/dos_graphics.hpp"
#include "ui/graphic_screen.hpp"
#include <algorithm>
#include <cstdio>
#include <iostream>
#include <stdexcept>

using namespace ep;
namespace {
void require(bool condition, const std::string& reason) { if (!condition) throw std::runtime_error(reason); }
const std::string fonts = EP_FONTS;

void letters() {
    constexpr int size = 100 * 64;
    LetterShapes serif(fonts + "/serif-r.ttf");
    const auto capital = serif.draw(U'H', size, 0), small = serif.draw(U'x', size, 0), deep = serif.draw(U'p', size, 0);
    require(capital.top >= -70 && capital.top <= -62 && capital.top + capital.height <= 2, "a capital stands on the line, two thirds of the size high");
    require(small.height < capital.height * 3 / 4, "small letters are lower");
    require(deep.top + deep.height > 15, "a p reaches below the line");
    require(*std::max_element(capital.ink.begin(), capital.ink.end()) == 255, "full ink inside");
    const auto ring = serif.draw(U'O', size, 0);
    require(ring.ink[static_cast<size_t>(ring.height / 2 * ring.width + ring.width / 2)] == 0, "an O is open inside");
    require(serif.draw(U'é', size, 0).height > small.height + 10, "an accent is drawn above its letter");
    require(serif.draw(U' ', size, 0).ink.empty(), "a space has no ink");
    require(serif.draw(U'H', size, 32).left >= capital.left, "moved to the right");
    require(serif.draw(U'\U0001F600', size, 0).height > 0, "a box for a letter the font hasn't got");
    bool refused = false;
    try { LetterShapes text(fonts + "/LICENSE.txt"); } catch (const std::runtime_error&) { refused = true; }
    require(refused, "only fonts are fonts");
    // A cut off font must not do harm.
    const std::string path = "damaged.tmp";
    const auto whole = read_file(fonts + "/serif-r.ttf");
    for (const size_t length : {size_t(5), size_t(300), size_t(40000), whole.size() / 2}) {
        write_file(path, whole.substr(0, length));
        try { LetterShapes cut(path); for (char32_t letter = 32; letter < 400; ++letter) cut.draw(letter, 1000, 0); } catch (const std::runtime_error&) {}
    }
    std::remove(path.c_str());
}

// Rows and columns that hold ink darker than paper.
struct Ink { int top = 1 << 20, bottom = -1, left = 1 << 20, right = -1; };
Ink ink_of(const PageImage& image, uint8_t lightest = kPageWhite - 1) {
    Ink ink;
    for (int row = 0; row < image.height; ++row)
        for (int column = 0; column < image.width; ++column)
            if (image.dots[static_cast<size_t>(row * image.width + column)] <= lightest) {
                ink.top = std::min(ink.top, row); ink.bottom = row;
                ink.left = std::min(ink.left, column); ink.right = std::max(ink.right, column);
            }
    return ink;
}

void pages() {
    const auto printer = parse_printer(read_file(std::string(EP_PRINTERS) + "/pdf.epf"));
    PictureImage red;
    red.width = red.height = 1;
    red.dots = {255, 0, 0};
    PageArtist artist(fonts, printer, [&](const std::string& name) { return name == "RED.PCX" ? &red : nullptr; });
    const auto draw = [&](const PrintedPage& page) {
        PageImage image(1000, 200);
        artist.draw(image, page, 0, 0, 1000); // A dot for each hundredth of an inch.
        return image;
    };
    PrintedPage page;
    page.width = 14400; page.height = 2880;
    PrintRun word;
    word.left = 1440; word.top = 960; word.text = U"H";
    page.runs = {word};
    const auto small = ink_of(draw(page));
    page.runs[0].look.half_points = 72;
    const auto large = ink_of(draw(page));
    require(small.left >= 100 && small.left <= 103, "a letter stands where it prints");
    const int ratio = (large.bottom - large.top + 1) * 10 / (small.bottom - small.top + 1);
    require(ratio >= 26 && ratio <= 34, "36 point letters are three times as large as 12 point ones");
    require(std::abs(large.bottom - small.bottom) <= 1, "all sizes stand on the same line");
    page.runs[0].text = U"────────"; // A rule an inch long.
    page.runs[0].width = 1440; page.runs[0].advance = 180;
    const auto rule = ink_of(draw(page));
    require(rule.left == 100 && rule.right == 199 && rule.bottom == rule.top, "a rule is one unbroken line");
    page.runs.clear();
    page.shades = {{0, 0, 1440, 1440, 50}};
    require(ink_of(draw(page)).right == 99, "shading ends where it should");
    page.shades.clear();
    page.pictures = {{1440, 240, 1440, 0, 1, "RED.PCX"}};
    const auto image = draw(page);
    require(page_color(image.dots[25 * 1000 + 150]) == 0xFF0000 && image.dots[25 * 1000 + 250] == kPageWhite, "a picture in its place");
    PageImage outside(50, 50);
    artist.draw(outside, page, -970, -30, 1000); // Partly out of view on every side.
    artist.draw(outside, page, 45, 45, 1000);
    for (int color = 0; color < kPageColors; ++color) require(page_color(nearest_page_color(page_color(color))) == page_color(color), "every color is its own nearest");
}

void sixel() {
    PageImage image(5, 7, kPageWhite);
    image.dots[0] = image.dots[5] = kPageBlack; // The two upper dots at the left.
    require(ui::sixel_data(image, 0, 7) == "\"1;1;5;7#0;2;0;0;0#0B$#15;2;100;100;100#15{!4~-#15!5@-", "Sixel as DEC describes it");
    require(ui::sixel_data(image, 6, 6) == "\"1;1;5;1#15;2;100;100;100#15!5@-", "only the rows there are");
}

void few() {
    require(ui::few_color(kPageBlack, 1, 2) == 0 && ui::few_colors()[ui::few_color(kPageWhite, 3, 1)] == kPageWhite, "black and white stay so");
    require(ui::few_colors()[ui::few_color(nearest_page_color(0xDDDDDD), 0, 3)] == 13, "light gray shading is even");
    for (int dot = 0; dot < 16; ++dot) require(ui::few_color(nearest_page_color(0xFF0000), dot / 4, dot % 4) == 6, "a color the card has is solid");
    const std::vector<ui::VideoMode> modes{{0x10, 640, 350, 16}, {0x12, 640, 480, 16}, {0x103, 800, 600, 256}, {0x105, 1024, 768, 256}};
    require(ui::choose_video_mode(modes, "640x480x16")->number == 0x12, "the mode asked for");
    require(ui::choose_video_mode(modes, "")->number == 0x103 && ui::choose_video_mode(modes, "9x9x2")->number == 0x103, "the best up to 800 dots");
    require(!ui::choose_video_mode({}, "640x480x16"), "no modes");
}
}  // namespace

int main() {
    try {
        letters();
        pages();
        sixel();
        few();
    } catch (const std::exception& error) {
        std::cerr << "Preview tests: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
