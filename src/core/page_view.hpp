#pragma once
// Lazy printed-page placement over the editor's existing wrapped lines.
#include "core/layout.hpp"
#include <deque>
#include <memory>

namespace ep {

// One line's rectangle, using page coordinates rather than document order.
struct PageLine {
    size_t line = 0; // Wrapped line index; no text or formatting is copied.
    size_t row = 0; // Row in the scrolling sheet, including gaps between pages.
    int left = 0; // Column's left edge inside the sheet.
    int width = 1; // Column's text width, excluding its insertion cursor cell.
    size_t page = 1; // Printed page identity for fields and the status bar.
    int band = 0; // Continuous sections stay in order before their neighbouring columns.
    // Compare cached placements with an independently rebuilt page in tests.
    const Line* fragment = nullptr; // Owned by the containing page; absent on ordinary pages.
    const Line& text(const Layout& layout) const { return fragment ? *fragment : layout.line(line); }
    bool operator==(const PageLine& other) const {
        return line == other.line && row == other.row && left == other.left && width == other.width &&
            page == other.page && band == other.band && ((!fragment && !other.fragment) ||
                (fragment && other.fragment && *fragment == *other.fragment));
    }
};

struct FrameObstacle {
    size_t paragraph = 0, first = 0, end = 0;
    size_t last_paragraph = 0;
    int left = 0, top = 0, width = 0, height = 0;
    int horizontal_gap = 0, vertical_gap = 0;
    bool operator==(const FrameObstacle&) const = default;
};

// One allocation per group of fragments; page copies retain stable text addresses.
class PageFragments {
public:
    size_t size() const { return lines_ ? lines_->size() : 0; }
    void clear() { lines_.reset(); }
    void resize(size_t count) { if (lines_) lines_->resize(count); }
    void push_back(Line line) {
        if (!lines_) lines_ = std::make_shared<std::deque<Line>>();
        lines_->push_back(std::move(line));
    }
    Line& back() { return lines_->back(); }
private:
    std::shared_ptr<std::deque<Line>> lines_;
};

// The rows wrapped beside frames lately. Laying out a page again asks for mostly the same rows, and
// wrapping one takes a 386 about 10 ms, so they are kept until their paragraph changes.
class WrappedRows {
public:
    Line row(const Document& document, const Layout& layout, size_t paragraph, size_t start, int width);
    void clear() { rows_.clear(); }
private:
    struct Row { uint32_t stamp; int width; Line line; };
    std::vector<Row> rows_;
    size_t oldest_ = 0; // The next to be replaced once there are enough.
};

// A cached page owns only small line rectangles, never document contents.
struct ViewPage {
    size_t first = 0; // First wrapped line on this page.
    size_t next = 0; // First wrapped line on the following page.
    bool ordered = true; // Ordinary body rectangles follow stored line order.
    int first_spacing = 0, next_spacing = 0; // Line spacing owed after an obstacle fragment.
    size_t first_offset = 0, next_offset = 0; // Continuation inside a base line split beside a frame.
    size_t top = 0; // Sheet row at the page's upper edge.
    int height = 54; // Body rows; two margin rows and two gap rows follow.
    int body_height = 54; // Body capacity after reserving running text that reaches the margins.
    int body_top = 1; // Margin rows above body; running text enables physical paper rows.
    PageFragments fragments; // Stable addresses for frame-only line slices.
    std::vector<int> band_heights; // Previous shortest heights are hints, never correctness assumptions.
    std::vector<FrameObstacle> frames; // Measured rectangles used to validate local reuse.
    std::vector<PageLine> running; // Repeated rectangles, referring to the original editable text.
    size_t number = 1; // The page's own number, which a section can restart.
    PageNumbering numbering; // Where and how it is printed, set by the section at the top of the page.
    WrappedRows* wrapped = nullptr; // Set only while the page is being laid out.
    mutable std::vector<size_t> navigation; // Navigable rectangles in visual order, filled on demand.
    std::vector<PageLine> lines; // Rectangles in reading order for navigation.
};

// A page's number as it stands on the edge of the sheet; the text is empty when none is printed.
struct PageNumberMark {
    size_t row = 0; // Sheet row of the page's top or bottom edge.
    int column = 0; // Where the first digit stands, counted from the edge of the sheet.
    std::string text;
    bool operator==(const PageNumberMark&) const = default;
};
// `width` is the number of characters across the text of the sheet.
PageNumberMark page_number_mark(const ViewPage& page, int width);

class PageView {
public:
    // Forget pages at and after an edit, preserving the preceding pages.
    void sync(const Layout& layout);
    // Work out one more page, suitable for a small idle-time step.
    bool settle_some(const Document& document, const Layout& layout);
    // Check a bounded batch of page fields during idle time; false requests another redraw.
    bool adjust_fields(const Document& document, Layout& layout, size_t budget);
    // Whether every remaining page has been worked out.
    bool settled(const Layout& layout) const;
    // Resolve a cursor line, building only through its page.
    PageLine locate(size_t line, const Document& document, const Layout& layout);
    PageLine locate(Position position, const Document& document, const Layout& layout);
    PageLine locate_cursor(Position position, size_t line, const Document& document, const Layout& layout) {
        return layout.positioned_paragraphs().empty() ? locate(line, document, layout) : locate(position, document, layout);
    }
    size_t column(Position position, const Document& document, const Layout& layout);
    Position position_at(const PageLine& place, size_t column, const Document& document, const Layout& layout) const;
    Position move(Position position, long rows, size_t column, bool screen, const Document& document, const Layout& layout);
    // The sheet row to scroll up to for a line: its bar and space above, and the paper's edge if next to it.
    size_t top_row(size_t line, const Document& document, const Layout& layout);
    // Resolve a visible sheet row, building only through that row.
    const ViewPage& at_row(size_t row, const Document& document, const Layout& layout);
    // Totals remain provisional while later pages await idle time.
    size_t known_pages() const { return total_hint_; }
    // Follow visible column order, including a picture placed after its surrounding text.
    size_t vertical_target(size_t line, bool forward, const Document& document, const Layout& layout);
    // Move by a screen's height in sheet coordinates, preferring the same column.
    size_t screen_target(size_t line, long rows, const Document& document, const Layout& layout);
private:
    bool reuse_page(ViewPage&, const Document&, const Layout&);
    bool shape_candidate_ = false; // The last edit may have left every page as it stood.
    mutable WrappedRows wrapped_rows_;
    size_t cursor_page_ = static_cast<size_t>(-1), cursor_place_ = 0;
    // Repeat matching running paragraphs without scanning body text.
    void add_running(ViewPage& page, const Document& document, const Layout& layout, bool first) const;
    // Give original source lines their repeated coordinates while preserving document-order lookup.
    void map_running_sources(ViewPage& page, const Layout& layout) const;
    void resolve_frames(ViewPage&, const Document&, const Layout&) const;
    // Fill the next page with bounded work, balancing completed sections.
    ViewPage compose(const Document& document, const Layout& layout) const;
    size_t total_hint_ = 1; // Keep the last complete total while an edit invalidates later pages.
    size_t field_checked_ = 0; // Field widths before this line agree with printed page numbers.
    size_t revision_ = 0; // Wrapped-line revision already observed.
    size_t reusable_ = 0; // Stale tail with unchanged line identities, available after pagination converges.
    size_t valid_ = 0; // Prefix of pages whose rectangles still agree with the text.
    std::vector<ViewPage> pages_; // Stale suffix is reused, avoiding mass destruction per key.
};

} // namespace ep
