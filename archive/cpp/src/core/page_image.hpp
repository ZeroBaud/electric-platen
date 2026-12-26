#pragma once
// Printed pages as pictures: the print engine's pages drawn in dots, for a screen that can show them.
// Colors are numbers in one fixed list, so that any screen with a palette can show the result.
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "core/letter_shapes.hpp"
#include "core/picture_image.hpp"
#include "core/print_pages.hpp"

namespace ep {

// Sixteen grays from black (0) to white (15), then 216 colors with six steps of red, green and blue.
constexpr int kPageGrays = 16, kPageColors = kPageGrays + 216;
constexpr uint8_t kPageBlack = 0, kPageWhite = kPageGrays - 1;
uint32_t page_color(int number);            // Red, green and blue in the low 24 bits.
uint8_t nearest_page_color(uint32_t color);

struct PageImage {
    int width = 0, height = 0;
    std::vector<uint8_t> dots; // Color numbers, row by row.
    PageImage(int width, int height, uint8_t color = kPageBlack) :
        width(width), height(height), dots(static_cast<size_t>(width) * static_cast<size_t>(height), color) {}
};

// Fills an area, as far as it lies inside the image.
void paint(PageImage& image, int left, int top, int right, int bottom, uint8_t color);

class PageArtist {
public:
    // Finds a linked picture, or nothing if it can't be shown.
    using PictureFinder = std::function<const PictureImage*(const std::string&)>;
    PageArtist(std::string font_folder, const PrinterDescription& printer, PictureFinder pictures);
    // Draws a page `width` dots wide, with its top left corner at a place that may lie outside the image.
    void draw(PageImage& image, const PrintedPage& page, int left, int top, int width);
    // Plain words outside the pages, such as a title. Returns where they end.
    int write(PageImage& image, const std::string& words, int left, int baseline, int size, uint8_t color, bool bold = false);

private:
    struct Place { int left, top, width, paper; int dots(int twips) const; }; // Where the page is, and its scale.
    LetterShapes& shapes(FontShape shape, bool bold, bool italic);
    void add_letter(PageImage& image, FontShape shape, bool bold, bool italic, char32_t letter, int size, int across, int baseline, uint8_t color);
    void add_run(PageImage& image, const PrintRun& run, const Place& place);
    void add_strokes(PageImage& image, const PrintRun& run, const Place& place);
    void add_picture(PageImage& image, const PrintPicture& slice, const Place& place);

    std::string folder_;
    const PrinterDescription& printer_;
    PictureFinder pictures_;
    std::map<int, std::unique_ptr<LetterShapes>> fonts_;
    std::map<std::pair<uint64_t, char32_t>, LetterImage> letters_; // Those drawn before.
    size_t letter_dots_ = 0;
};

}  // namespace ep
