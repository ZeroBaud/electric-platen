#pragma once
// The print engine's pages: what stands where on the paper, for any output to use. The preview draws
// them; a PDF file or a printer will write them. Nothing here knows about printers or screens.
//
// Places are in twips (1440 to an inch) from the paper's top left corner, so that outputs needn't
// share the editor's cells. With a printer whose letters have real widths, lines break by those;
// otherwise every letter is a tenth of an inch wide. Lines are a sixth of an inch high.
#include <ctime>
#include <optional>
#include <string>
#include <vector>

#include "core/document.hpp"
#include "core/layout.hpp"
#include "core/page_view.hpp"
#include "core/printer.hpp"

namespace ep {

constexpr int kPrintCell = 144, kPrintRow = 240; // Twips of one letter and one line.

// How letters should look. An output that can't do something chooses its own stand-in.
struct PrintLook {
    bool bold = false, italic = false, strike = false, small_capitals = false;
    unsigned char underlines = 0; // 0, 1 or 2
    signed char baseline = 0;     // Raised above 0 or lowered below it, in half points.
    unsigned char font = 0;       // Word's font number; the printer description names it.
    unsigned char half_points = 24;
    bool operator==(const PrintLook&) const = default;
};

// Letters side by side that look the same. Borders and rules are box-drawing characters.
struct PrintRun {
    int left = 0, top = 0;
    int width = 0;   // From the first letter's left edge to the last one's right edge.
    int advance = 0; // From one letter to the next; 0 if each has its font's own width.
    std::u32string text;
    PrintLook look;
};

// A gray area behind the letters.
struct PrintShade { int left = 0, top = 0, width = 0, height = 0; unsigned percent = 0; };

// One line's height of a picture, over the box that stands for it. An output that can't show it leaves the box.
struct PrintPicture {
    int left = 0, top = 0, width = 0;
    int part = 0, parts = 1; // Which slice of the whole picture this is, from 0 at the top.
    std::string name;        // As the document links to it.
};

struct PrintedPage {
    int width = 0, height = 0;
    std::vector<PrintRun> runs; // A later one covers an earlier one in the same place.
    std::vector<PrintShade> shades;
    std::vector<PrintPicture> pictures;
};

// A document laid out as it prints: without hidden text and marks, which can move its page breaks.
// The document must stay unchanged while this is in use.
class PrintPages {
public:
    // Without a printer, or with one whose letters are all a tenth of an inch wide, lines break as on screen.
    PrintPages(const Document& document, int default_tab_twips, const std::tm& clock, const PrinterDescription* printer = nullptr,
               const PageSetup& page = {});
    size_t count() const { return tops_.size(); }
    PrintedPage page(size_t index);
    // A page's paper, without working out what is on it.
    struct Paper { int width = 0, height = 0; };
    Paper paper(size_t index);
    // The usual width of this document's letters, in twips.
    int usual_letter() const;

private:
    const Document& document() const { return cleaned_ ? *cleaned_ : original_; }
    const SectionGeometry& section_of(const ViewPage& page) const;
    bool measured() const { return printer_.has_value(); }
    int units(int twips) const { return (twips + layout_.unit() / 2) / layout_.unit(); }
    void add_number(PrintedPage& page, const ViewPage& source, const SectionGeometry& section) const;
    void add_picture(PrintedPage& page, const Line& line, const PicturePlace& picture, int left, int row) const;
    void add_border(PrintedPage& page, const Line& line, const ParagraphLayout& paragraph, int left, int border_left, int border_right, int row) const;
    void add_words(PrintedPage& page, const PageLine& place, const ParagraphLayout& paragraph, int left, int row, size_t length) const;
    // One line of text, in the layout's units from the paper's left edge.
    void add_line(PrintedPage& page, const PageLine& place, int left, int row) const;
    const Document& original_;
    std::optional<PrinterDescription> printer_; // Only if its letters have real widths.
    std::optional<Document> cleaned_; // A copy, made only if there is something not to print.
    Layout layout_;
    PageView view_;
    std::vector<size_t> tops_; // Where each page begins among the view's rows.
};

}  // namespace ep
