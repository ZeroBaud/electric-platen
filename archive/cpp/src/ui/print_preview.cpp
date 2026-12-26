// File > Print Preview: the print engine's pages, drawn as sheets of paper. Nothing can be edited here.
// This is the preview for text screens; graphic_preview.cpp has the one that shows the pages as they print.
#include "ui/screen_parts.hpp"

#include <algorithm>
#include <ctime>
#include <map>

#include "core/print_pages.hpp"
#include "ui/mouse_furniture.hpp"
#include "ui/tui_parts.hpp"

namespace ep {
namespace {
// Terminals can't raise, strike or enlarge letters; those print, but look plain or underlined here.
int paper_attributes(const PrintLook& look) {
    int attributes = ui::attribute(ui::FIELD);
    if (look.bold) attributes |= A_BOLD;
    if (look.underlines || look.strike) attributes |= A_UNDERLINE;
    if (look.italic) {
#ifdef A_ITALIC
        attributes |= (termattrs() & A_ITALIC) ? A_ITALIC : A_UNDERLINE;
#else
        attributes |= A_UNDERLINE;
#endif
    }
    return attributes;
}

int rows_of(const PrintedPage& page) { return (page.height + kPrintRow / 2) / kPrintRow; }

bool is_stroke(char32_t letter) { return letter >= 0x2500 && letter < 0x25A0; } // Lines and blocks.

// One page, whose row `first_row` is at the top of the window; a negative one leaves room above it.
// A screen column stands for `cell` twips of the paper.
void draw_sheet(const PrintedPage& page, int window_top, int window_height, int first_row, int first_column, int cell) {
    const int width = page.width / cell, height = rows_of(page);
    const int left = width < COLS ? (COLS - width) / 2 : -first_column; // A narrow page is centered.
    const int shown_left = std::max(0, left), shown_right = std::min(COLS, left + width);
    const int shown_top = std::max(0, -first_row), shown_bottom = std::min(window_height, height - first_row);
    if (shown_bottom <= shown_top) return;
    ui::fill(window_top + shown_top, shown_left, shown_bottom - shown_top, shown_right - shown_left, ui::FIELD);
    const auto put = [&](int row, int column, std::u32string text) {
        row -= first_row;
        column += left;
        if (row < shown_top || row >= shown_bottom) return;
        if (column < shown_left) {
            const auto cut = static_cast<size_t>(shown_left - column);
            if (cut >= text.size()) return;
            text.erase(0, cut);
            column = shown_left;
        }
        if (column >= shown_right) return;
        text.resize(std::min(text.size(), static_cast<size_t>(shown_right - column)));
        for (auto& letter : text) if (std::u32string(U"━┃┏┓┗┛┳┻").find(letter) != std::u32string::npos) letter = U'█';
        ui::put(window_top + row, column, text);
    };
    // Words can be wider here than on paper: they then push on those after them, so that all can be read.
    std::vector<const PrintRun*> words, strokes;
    for (const auto& run : page.runs) (run.advance && is_stroke(run.text.front()) ? strokes : words).push_back(&run);
    std::stable_sort(words.begin(), words.end(), [](const auto* first, const auto* second) {
        return first->top != second->top ? first->top < second->top : first->left < second->left;
    });
    const PrintRun* before = nullptr;
    int free = 0; // The first column after that one.
    for (const auto* run : words) {
        int column = run->left / cell;
        if (cell != kPrintCell && before && before->top == run->top) {
            constexpr int touching = 5; // Twips lost to rounding between parts of one word.
            column = run->left <= before->left + before->width + touching ? free : std::max(column, free + (run->text == U" " ? 0 : 1));
        }
        attrset(paper_attributes(run->look));
        put(run->top / kPrintRow, column, run->text);
        before = run;
        free = column + static_cast<int>(run->text.size());
    }
    for (const auto* run : strokes) {
        attrset(paper_attributes(run->look));
        if (cell == kPrintCell) put(run->top / kPrintRow, run->left / cell, run->text);
        else if (run->text.size() == 1) put(run->top / kPrintRow, (run->left + run->width / 2) / cell, run->text);
        else put(run->top / kPrintRow, run->left / cell,
            std::u32string(static_cast<size_t>((run->left + run->width) / cell - run->left / cell + 1), run->text.front()));
    }
    attrset(A_NORMAL);
    // Shading goes on last: it colors the cells and leaves their letters.
    for (const auto& shade : page.shades) {
        // Only cells it covers whole: a border's own cell would show gray on both sides of the line.
        const int from = std::max(shown_left, left + (shade.left + cell - 1) / cell);
        const int to = std::min(shown_right, left + (shade.left + shade.width) / cell);
        for (int line = (shade.top + kPrintRow - 1) / kPrintRow; line < (shade.top + shade.height) / kPrintRow; ++line)
            if (const int row = line - first_row; row >= shown_top && row < shown_bottom && to > from)
                ui::paper_shade(window_top + row, from, to - from, shade.percent);
    }
    attrset(A_NORMAL);
}
}  // namespace

// The title above the pages and the keys below them.
void Screen::preview_bars(int page, int pages, const std::string& keys) {
    ui::fill(0, 0, 1, COLS, ui::FRAME);
    attrset(ui::attribute(ui::FRAME));
    const std::string place = "Page " + std::to_string(page) + " of " + std::to_string(pages);
    ui::text(0, 1, "Print Preview: " + base_name(editor_.filename()), std::max(0, COLS - 8 - ui::width_of(place)));
    ui::text(0, std::max(1, COLS - 6 - ui::width_of(place)), place);
    const auto close = ui::close_area(0, COLS);
    attrset(ui::attribute(ui::CLOSE_MARK) | A_BOLD);
    ui::text(close.top, close.left, " x ");
    ui::fill(LINES - 1, 0, 1, COLS, ui::MESSAGE);
    attrset(ui::attribute(ui::MESSAGE));
    ui::text(LINES - 1, 1, keys, COLS - 2);
    attrset(A_NORMAL);
    curs_set(0);
}

void Screen::print_preview() {
    screen_valid_ = false; // The pages cover the editor's screen.
    attrset(ui::attribute(ui::MESSAGE));
    ui::fill(LINES - 1, 0, 1, COLS, ui::MESSAGE);
    attrset(ui::attribute(ui::MESSAGE));
    ui::text(LINES - 1, 1, "Preparing the pages...", COLS - 2);
    refresh();
    try {
        const auto now = std::time(nullptr);
        PrintPages pages(editor_.document(), editor_.default_tab_twips(), *std::localtime(&now), &printer_, editor_.page());
        std::string reason; // Why the pages can't be shown as pictures.
        if (graphic_preview(pages, reason)) { curs_set(1); return; }
        // Small letters get narrower columns, so that a line has room for as many as on paper.
        const int cell = std::clamp(pages.usual_letter(), 72, kPrintCell);
        const int last_page = static_cast<int>(pages.count()) - 1;
        // The pages lie below each other, with a gap between them.
        constexpr int gap = 2;
        std::vector<int> tops{0}; // One more than there are pages.
        int widest = 0;
        for (int page = 0; page <= last_page; ++page) {
            const auto paper = pages.paper(static_cast<size_t>(page));
            tops.push_back(tops.back() + paper.height / kPrintRow + gap);
            widest = std::max(widest, paper.width / cell);
        }
        const auto page_at = [&](int row) {
            return std::clamp(static_cast<int>(std::upper_bound(tops.begin(), tops.end(), row) - tops.begin()) - 1, 0, last_page);
        };
        std::map<int, PrintedPage> ready; // Only the pages in view: a long document has many.
        int first_row = tops[static_cast<size_t>(std::clamp(static_cast<int>(editor_.page_number()) - 1, 0, last_page))];
        int first_column = std::max(0, (widest - COLS) / 2);
        if (widest > COLS) { // Begin where the text does, rather than in the middle of its lines.
            int text_left = widest;
            for (const auto& run : pages.page(static_cast<size_t>(page_at(first_row))).runs) text_left = std::min(text_left, run.left / cell);
            first_column = std::min(first_column, std::max(0, text_left - 2));
        }
        while (true) {
            const int height = std::max(1, LINES - 2);
            const int lowest = std::max(0, tops.back() - gap - height);
            first_row = std::clamp(first_row, 0, lowest);
            first_column = std::clamp(first_column, 0, std::max(0, widest - COLS));
            if (const auto desk = ui::desk_attribute()) ui::fill(1, 0, height, COLS, *desk);
            else ui::fill(1, 0, height, COLS, ui::TEXT);
            const int first_page = page_at(first_row), end_page = page_at(first_row + height - 1);
            std::erase_if(ready, [&](const auto& page) { return page.first < first_page || page.first > end_page; });
            for (int page = first_page; page <= end_page; ++page) {
                if (!ready.contains(page)) ready[page] = pages.page(static_cast<size_t>(page));
                draw_sheet(ready[page], 1, height, first_row - tops[static_cast<size_t>(page)], first_column, cell);
            }
            // The page that takes up the middle of the window is the one being looked at.
            const int shown = page_at(first_row + height / 2);
            preview_bars(shown + 1, last_page + 1, reason.empty() ? "PgUp/PgDn, arrows  Move    Home/End  First/last page    Esc  Close" :
                "Esc  Close    Text only: " + reason);
            const auto close = ui::close_area(0, COLS);
            refresh();

            wint_t key = 0;
            int status = 0;
            const auto input = ui::read_dialog_key(status, key);
            if (status == ERR) continue;
            if (input.key == ui::DialogKey::Escape) break;
            if (status == KEY_CODE_YES && key == KEY_MOUSE) {
                const auto event = ui::read_mouse();
                if (!event) continue;
                if (event->kind == ui::MouseKind::WheelUp) first_row -= 3;
                if (event->kind == ui::MouseKind::WheelDown) first_row += 3;
                if (event->kind == ui::MouseKind::Press && event->button == 1 && close.contains(event->row, event->column)) break;
                continue;
            }
            if (input.key == ui::DialogKey::Space) { first_row += height - 1; continue; }
            if (status != KEY_CODE_YES) continue;
            switch (key) {
                case KEY_UP: --first_row; break;
                case KEY_DOWN: ++first_row; break;
                case KEY_PPAGE: first_row -= height - 1; break;
                case KEY_NPAGE: first_row += height - 1; break;
                case KEY_LEFT: --first_column; break;
                case KEY_RIGHT: ++first_column; break;
                case KEY_HOME: first_row = 0; break;
                case KEY_END: first_row = tops[static_cast<size_t>(last_page)]; break;
                default: break;
            }
        }
    } catch (const std::exception& error) {
        ui::ask(redraw(), "Print Preview", message_lines(error.what()), {"OK"});
    }
    curs_set(1);
}
}  // namespace ep
