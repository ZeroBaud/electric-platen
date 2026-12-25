// The print engine: what stands where on the paper.
#include "core/editor.hpp"
#include "core/print_pages.hpp"
#include "core/textio.hpp"
#include "core/utf8.hpp"
#include "core/worddoc.hpp"
#include <algorithm>
#include <iostream>
#include <map>
#include <stdexcept>

using namespace ep;
namespace {
void require(bool condition, const std::string& reason) { if (!condition) throw std::runtime_error(reason); }

// The page as rows of text, for comparing.
std::vector<std::u32string> rows_of(const PrintedPage& page) {
    std::vector<std::u32string> rows(static_cast<size_t>(page.height / kPrintRow), std::u32string(static_cast<size_t>(page.width / kPrintCell), U' '));
    for (const auto& run : page.runs) {
        require(run.left >= 0 && run.top >= 0 && run.top < page.height, "ink on the paper");
        for (size_t letter = 0; letter < run.text.size(); ++letter) {
            const size_t column = static_cast<size_t>(run.left / kPrintCell) + letter;
            auto& row = rows[static_cast<size_t>(run.top / kPrintRow)];
            if (column < row.size()) row[column] = run.text[letter];
        }
    }
    return rows;
}
// Row and column of some text, or -1.
std::pair<int, int> find(const PrintedPage& page, const std::u32string& text) {
    const auto rows = rows_of(page);
    for (size_t row = 0; row < rows.size(); ++row)
        if (const auto column = rows[row].find(text); column != std::u32string::npos) return {static_cast<int>(row), static_cast<int>(column)};
    return {-1, -1};
}
PrintPages pages_of(const Editor& editor) { return PrintPages(editor.document(), editor.default_tab_twips(), std::tm{}); }

void margins_and_pages() {
    Editor editor;
    for (int line = 0; line < 60; ++line) { editor.type(U"Line " + from_utf8(std::to_string(line))); editor.enter(); }
    auto pages = pages_of(editor);
    require(pages.count() == 2, "sixty lines need two pages");
    const auto first = pages.page(0);
    require(first.width == 85 * kPrintCell && first.height == 66 * kPrintRow, "letter paper");
    const int left = find(first, U"Line 0").second;
    require(find(first, U"Line 0").first == 6, "one inch above the text");
    require(left >= 10 && left <= 13, "the left margin");
    require(find(first, U"Line 53").first == 59 && find(first, U"Line 54").first < 0, "54 lines on a page");
    require(find(pages.page(1), U"Line 54") == std::pair(6, left), "the second page starts at its margin");
}

// A Word file that stores no margins has Word's: 1.25 inches on both sides. A new document has 1 inch.
void default_margins() {
    const auto check = [](Editor& editor, int margin, int letters) {
        editor.view_width(1);
        const auto& section = editor.layout().section_for(0);
        require(section.left_twips == margin && section.paper_twips - section.left_twips - section.text_twips == margin, "the same margin on both sides");
        require(editor.layout().widest_columns() == letters, "letters in a line");
        PrintPages pages(editor.document(), 720, std::tm{}, nullptr, editor.page());
        require(find(pages.page(0), U"word").second == (margin + 72) / 144, "the printed left margin");
    };
    Editor fresh;
    fresh.type(U"word word");
    check(fresh, 1440, 65);
    const std::string path = "margins.tmp";
    fresh.save(path, Editor::FileFormat::Word);
    Editor opened;
    opened.load(path);
    std::remove(path.c_str());
    check(opened, 1800, 60);
    opened.clear();
    opened.type(U"word word");
    check(opened, 1440, 65);
}

// Hidden text takes no room, and a paragraph that is hidden altogether leaves no empty line.
void hidden_text() {
    Editor editor;
    editor.type(U"ab"); editor.format_character(CharacterField::Hidden, 1); editor.type(U"SECRET");
    editor.format_character(CharacterField::Hidden, 0); editor.type(U"cd"); editor.enter();
    editor.type(U"gone"); editor.enter(); editor.type(U"next");
    editor.place_cursor({1, 0}); editor.place_cursor({2, 0}, true);
    editor.format_character(CharacterField::Hidden, 1);
    const auto version = editor.document().version();
    auto pages = pages_of(editor);
    const auto page = pages.page(0);
    require(find(page, U"abcd").first == 6 && find(page, U"SECRET").first < 0, "hidden letters left out");
    require(find(page, U"next").first == 7, "hidden paragraph left out");
    require(editor.document().version() == version && editor.document()[0] == U"abSECRETcd", "the document stays as it is");
}

void looks() {
    Editor editor;
    editor.format_character(CharacterField::Bold, 1); editor.type(U"bold");
    editor.format_character(CharacterField::Bold, 0); editor.type(U" plain   ");
    const auto page = pages_of(editor).page(0);
    require(page.runs.size() == 2, "one run for each look");
    require(page.runs[0].text == U"bold" && page.runs[0].look.bold, "bold run");
    require(page.runs[1].text == U" plain" && !page.runs[1].look.bold, "spaces at the end leave no ink");
}

// Column lines run through every row of a table and join its frame.
void table() {
    Editor editor;
    editor.type(U"one\ttwo"); editor.enter(); editor.type(U"\t2");
    editor.select_all();
    editor.format_tabs({{TabEdit::Set, 1440, {}, ParagraphLayout::LeftTab, 0}, {TabEdit::Set, 2880, {}, ParagraphLayout::LeftTab, 0}});
    BorderPatch box;
    box[0] = ParagraphLayout::BoxBorder;
    box[static_cast<size_t>(BorderField::Shading)] = 10;
    editor.format_borders(box);
    // Our Tabs box can't make a column line yet, but Word's files have them: turn the first stop into one.
    std::vector<ParagraphData> paragraphs{editor.document().paragraph_data(0), editor.document().paragraph_data(1)};
    for (auto& paragraph : paragraphs) {
        const auto stop = paragraph.para_format.find("\xA0\x05"); // 1440, low byte first; the kind follows.
        require(stop != std::string::npos, "a stored stop");
        paragraph.para_format[stop + 2] = ParagraphLayout::BarTab;
    }
    const Document document(paragraphs);
    const auto page = PrintPages(document, 720, std::tm{}).page(0);
    // Shading ends at the frame's lines, in the middle of their cells.
    const auto corner = find(page, U"┌"), end = find(page, U"┘");
    require(!page.shades.empty(), "shaded");
    for (const auto& shade : page.shades)
        require(shade.left == corner.second * kPrintCell + kPrintCell / 2 && shade.top >= corner.first * kPrintRow + kPrintRow / 2 &&
                shade.left + shade.width == end.second * kPrintCell + kPrintCell / 2 &&
                shade.top + shade.height <= end.first * kPrintRow + kPrintRow / 2, "shading stays inside the frame");
    const auto rows = rows_of(page);
    const auto top = std::find_if(rows.begin(), rows.end(), [](const auto& row) { return row.find(U'┌') != std::u32string::npos; });
    require(top != rows.end(), "a frame");
    const size_t bar = top->find(U'┬');
    require(bar != std::u32string::npos && top[1][bar] == U'│' && top[2][bar] == U'│' && top[3][bar] == U'┴', "column line from top to bottom");
}

// With real letter widths, lines hold what fits on paper and end at the margin.
void real_widths() {
    const auto pdf = parse_printer(read_file(std::string(EP_PRINTERS) + "/pdf.epf"));
    require(pdf.measured() && !parse_printer(read_file(std::string(EP_PRINTERS) + "/tty.epf")).measured(), "which printers measure");
    // Adobe's tables: a 10 point Times "e" is 444 thousandths of its size, a bold Helvetica "A" 722.
    require(pdf.letter_width(16, false, false, 20, U'e') == 89 && pdf.letter_width(8, true, false, 20, U'A') == 144, "widths from the table");
    require(pdf.letter_width(0, false, false, 24, U'i') == 144 && pdf.letter_width(24, false, false, 20, U'e') == 89, "Courier and a stand-in");
    const std::u32string sentence = U"The quick brown fox jumps over the lazy dog while the band plays on. ";
    const auto lines_in = [&](int font, ParagraphLayout::Alignment alignment) {
        Editor editor;
        editor.format_character(CharacterField::Font, font);
        editor.format_character(CharacterField::Size, 20);
        for (int repeat = 0; repeat < 12; ++repeat) editor.type(sentence);
        ParagraphPatch patch;
        patch[static_cast<size_t>(ParagraphField::Alignment)] = alignment;
        editor.format_paragraph(patch);
        PrintPages pages(editor.document(), 720, std::tm{}, &pdf);
        const auto page = pages.page(0);
        std::map<int, std::pair<int, int>> ends; // By line: where its ink begins and ends.
        std::u32string words;
        for (const auto& run : page.runs) {
            auto& line = ends.try_emplace(run.top, page.width, 0).first->second;
            line = {std::min(line.first, run.left), std::max(line.second, run.left + run.width)};
            words += run.text + U' ';
        }
        std::u32string typed;
        for (int repeat = 0; repeat < 12; ++repeat) typed += sentence;
        require(words == typed, "every word once, in order");
        return ends;
    };
    constexpr int left = 1440, right = 1440 + 9360; // A new document has 1 inch on both sides.
    const auto times = lines_in(16, ParagraphLayout::Left), courier = lines_in(0, ParagraphLayout::Left);
    require(times.size() < courier.size(), "Times holds more on a line");
    for (const auto& line : times) require(line.second.first == left && line.second.second <= right, "inside the margins");
    const auto justified = lines_in(16, ParagraphLayout::Justified);
    for (auto line = justified.begin(); std::next(line) != justified.end(); ++line)
        require(line->second == std::pair(left, right), "justified to both margins");
    for (const auto& line : lines_in(8, ParagraphLayout::Right)) require(line.second.second == right, "flush right");
    // Everything in the demos and in tables lands on the paper.
    for (const char* name : {"NEWSLET.DOC", "REPORT.DOC", "INVOICE.DOC", "CHARACTR.DOC"}) {
        Editor demo;
        demo.load(std::string(EP_DEMOS) + "/" + name);
        PrintPages pages(demo.document(), demo.default_tab_twips(), std::tm{}, &pdf);
        for (size_t index = 0; index < pages.count(); ++index) {
            const auto page = pages.page(index);
            for (const auto& run : page.runs)
                require(run.left >= 0 && run.width > 0 && run.left + run.width <= page.width && run.top < page.height, std::string("on the paper: ") + name);
        }
    }
    bool rejected = false;
    try { parse_printer("ep-printer-fonts 1\nname \"Bad\"\nfont 3 \"No width\" 0 24\n"); } catch (const std::runtime_error&) { rejected = true; }
    require(rejected, "a font needs some width");
}

void page_numbers() {
    Editor editor;
    editor.type(U"text");
    PageNumberPatch patch;
    patch[static_cast<size_t>(PageNumberField::Place)] = 2;
    patch[static_cast<size_t>(PageNumberField::Alignment)] = 2;
    patch[static_cast<size_t>(PageNumberField::Distance)] = 720;
    patch[static_cast<size_t>(PageNumberField::Start)] = 7;
    editor.format_page_numbers(patch);
    const auto place = find(pages_of(editor).page(0), U"7");
    require(place.first == 63, "half an inch above the paper's end");
    require(place.second >= 38 && place.second <= 46, "in the middle");
}

// Every demo prints all its pages, with nothing outside the paper, on as many pages as Layout shows
// unless it has hidden text.
void demos() {
    for (const std::string name : {"LETTER", "CHARACTR", "PARAGRAF", "INVOICE", "NEWSLET", "REPORT", "HANDBOOK", "STYLES"}) {
        Editor editor;
        editor.load(std::string(EP_DEMOS) + "/" + name + ".DOC");
        auto pages = pages_of(editor);
        require(pages.count() > 0, name);
        size_t ink = 0;
        for (size_t page = 0; page < pages.count(); ++page) {
            const auto printed = pages.page(page);
            for (const auto& run : printed.runs)
                require(run.left + static_cast<int>(run.text.size()) * run.advance <= printed.width, name + ": ink beyond the paper");
            for (const auto& row : rows_of(printed)) ink += static_cast<size_t>(std::count_if(row.begin(), row.end(), [](char32_t c) { return c != U' '; }));
        }
        require(ink > 50, name + " has text");
    }
    // Sections with other column widths are still on the same paper.
    Editor news;
    news.load(std::string(EP_DEMOS) + "/NEWSLET.DOC");
    auto sheets = pages_of(news);
    for (size_t page = 0; page < sheets.count(); ++page) require(sheets.paper(page).width == sheets.paper(0).width, "one width of paper");
    Editor report;
    report.load(std::string(EP_DEMOS) + "/REPORT.DOC");
    auto pages = pages_of(report);
    require(pages.count() == 3, "the report has three pages");
    require(find(pages.page(1), U"Page 2").first >= 0, "its header shows the page");
}
}  // namespace

int main() {
    try {
        margins_and_pages();
        default_margins();
        hidden_text();
        looks();
        table();
        real_widths();
        page_numbers();
        demos();
        std::cout << "print tests passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
