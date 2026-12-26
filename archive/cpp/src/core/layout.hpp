#pragma once
// Word wrap and page breaks. Printer-neutral for now: a fixed number of
// columns per line and lines per page. Fonts with their own widths come with
// the printer descriptions.
#include <vector>
#include <ctime>
#include <memory>
#include <optional>

#include "core/document.hpp"
#include "core/gap_list.hpp"
#include "core/settings.hpp"

namespace ep {
struct PrinterDescription;

// Cumulative work counters for reproducible layout benchmarks.
struct LayoutWork {
    size_t wrapped_fragments = 0, placed_lines = 0, reused_pages = 0;
};
inline LayoutWork& layout_work() { static LayoutWork work; return work; }
inline void count_layout_work(size_t LayoutWork::* counter) {
#ifdef EP_LAYOUT_STATISTICS
    ++(layout_work().*counter);
#else
    (void)counter;
#endif
}

struct PageSetup {
    int form_lines = 66;     // 11-inch form at 6 lines per inch
    int top_margin = 6;      // 1 inch
    int bottom_margin = 6;   // 1 inch
    // For a document that stores no margins: 65 letters is a 6.5-inch line, with 1 inch left and right.
    // Zero means Word's own defaults, 1.25 inches, which Word 5.5 uses for such a file.
    int columns = 65;
    int layout_width = 0; // Zero is Draft; anything else is Layout, which always has the printed width.
    // Set for printing with fonts whose letters have real widths: Layout then measures across the page
    // in twips instead of screen cells. It must outlive the layout.
    const PrinterDescription* printer = nullptr;
    // Set to break the screen's lines where this printer will. Letters still take one cell each, so a
    // line can be longer than its column.
    std::shared_ptr<const PrinterDescription> breaks = nullptr;
    int body_lines() const { return form_lines - top_margin - bottom_margin; }
};

// Screen geometry decoded independently of file reading and writing.
struct ParagraphLayout {
    // MS 1989 Appendix PAP names these btcNone, btcBox and btcLines.
    enum BorderType { NoBorder = 0, BoxBorder = 1, SideBorders = 2 };
    // PAP bscSingle, bscBold, bscDouble and bscThick.
    enum BorderStyle { SingleLine = 0, BoldLine = 1, DoubleLine = 2, SolidBlock = 3 };
    // PAP byte 17 assigns successive low bits to the four sides.
    enum BorderSide { BorderLeft = 1, BorderRight = 2, BorderAbove = 4, BorderBelow = 8 };
    enum Alignment { Left, Centre, Right, Justified };
    // Word's tab descriptor uses these kind numbers in its low three bits.
    enum TabKind { LeftTab = 0, CentreTab = 1, RightTab = 2, DecimalTab = 3, BarTab = 4 };
    // A stored ruler stop, in twips from the column's left margin (Word's TBD).
    struct TabStop {
        int position = 0; // Absolute column coordinate, independent of paragraph indent.
        unsigned kind = 0; // Left, centre, right, decimal or bar.
        unsigned leader = 0; // None, dots, hyphens or underline.
    };
    std::vector<TabStop> tabs; // Explicit stops only; defaults are not ruler marks.
    Alignment alignment = Left; // Placement inside the paragraph boundaries.
    int left = 0; // Left boundary distance in twips.
    int right = 0; // Right boundary distance in twips.
    int first = 0; // Signed displacement of the first line from the left boundary.
    int spacing = 0; // Signed line distance; zero uses the single-line screen base.
    int before = 0; // Blank distance before the paragraph in twips.
    int after = 0; // Blank distance after the paragraph in twips.
    unsigned border_type = 0; // Stored border kind: none, box, or selected sides.
    unsigned border_style = 0; // Single, bold, double, or solid block.
    unsigned border_sides = 0; // Left, right, above and below in the low four bits.
    unsigned border_color = 0; // Original colour identity; display may approximate it.
    unsigned shading = 0; // Stored shading percentage, independent of external styles.
    unsigned shading_color = 0; // Original shading colour is retained without alteration.
    bool styled = false; // External styles cannot yet supply screen geometry.
    unsigned style = 0; // Style identity retained even when geometry is unavailable.
};
// Expand the stored prefix for display without modifying the stored bytes.
ParagraphLayout paragraph_layout(const FormatBytes& bytes);

// A validated hidden picture-link line; no image contents are loaded.
struct PicturePlace {
    size_t end = 0; // Stored boundary after the link and optional new-line separator.
    std::u32string name; // File name as written by the author.
    std::u32string size; // Original measurements, for the box label.
    int width = 0; // Width in thousandths of an inch before screen scaling.
    int height = 0; // Height in thousandths of an inch before screen scaling.
};
// Reject incomplete or ambiguous links so their original text stays editable.
std::optional<PicturePlace> picture_place(const Document& document, size_t paragraph);

struct Line {
    bool operator==(const Line&) const = default;
    // Boundary flags make keep pagination local; ordinary lines have neither bit.
    enum Keep { KeepParagraph = 1, KeepFollowing = 2 };
    size_t paragraph;       // paragraph it comes from
    size_t start;      // first character
    size_t length;     // characters, including spaces it ends with
    bool last;         // last line of its paragraph
    size_t page_number = 1; // cached page for frequent screen queries
    size_t page_line = 1;   // cached body line; rules do not consume one
    bool footnotes = false; // Display-only divider before the first note; never a cursor position.
    bool blank = false; // Spacing consumes a body line but cannot hold the cursor.
    size_t origin = 0; // Screen column of the first character, including alignment.
    std::vector<size_t> columns{}; // Stored-character cell boundaries; empty means consecutive cells.
    bool outside = false; // Space after the paragraph, beyond its borders and shading.
    unsigned border_rule = 0; // Above or below border row; blank keeps it off cursor paths.
    size_t picture_row = 0; // One-based box row; zero is ordinary text.
    size_t picture_height = 0; // Total box rows, including its outline.
    size_t picture_width = 0; // Scaled cell width, including its outline.
    bool automatic_page = false; // draw a boundary only when text fills a page
    size_t page_used = 0; // Lines used on the page before this one; lets page counting resume here.
    size_t page_rules = 0; // Automatic page boundaries up to and including the one above this line.
    bool column_break = false; // Cached character 14 at the line end, for page-shape reuse.
    bool break_rule = false; // A page or section break drawn as a rule: what follows starts a new page.
    unsigned char following_start = 2; // Cached start after a section rule; Draft needs no document scan.
    unsigned char running = 0; // PAP running-head flags; Layout removes these rows from body flow.
    unsigned char keep = 0; // First/last paragraph row carries the applicable Keep flags.
};

// Geometry needed to snake text through a printed section.
struct PageNumbering {
    unsigned char place = 0; // 0 none, 1 top of the page, 2 bottom
    unsigned char alignment = 0; // 0 from the left edge, 1 right margin, 2 center, 3 left margin
    unsigned char style = 0; // see page_number_text()
    uint16_t start = 65535; // first number, or 65535 to go on from the section before
    int left = 0; // from the left margin, in twips; can be negative
    int text_width = 1; // all columns together, in twips
    int top = 720; // from the top of the paper, in twips, even at the bottom of the page
};
struct SectionGeometry {
    int count = 1; // Newspaper columns, bounded for damaged files.
    int width = 65; // Body column width; running paragraphs can span every column.
    int gap = 0; // Screen cells between neighbouring columns.
    int height = 54; // Printable body rows on a page.
    unsigned start = 0; // Word bkc: same page, column, page, odd page or even page.
    size_t identity = 0; // Section identity survives local paragraph splits without renumbering the tail.
    int paper_width = 85; // Rounded paper width.
    int text_twips = 9360; // Full text width before screen scaling.
    int column_twips = 9360; // One physical column.
    int top_margin = 6; // Fixed-cell distance from paper edge to body.
    int paper_height = 66; // Paper rows, used only where running text needs real margins.
    int header_row = 3; // Header distance from the top, rounded to a screen row.
    int left_margin = 13; // Screen cells from the paper edge to the text.
    int paper_twips = 12240, left_twips = 1800; // The same two as stored; sections' screen cells are rounded differently.
    int footer_row = 63; // Footer distance from the top, as stored by Word.
    PageNumbering numbers; // Insert > Page Numbers.
};

// Where a sheet of paper begins and ends across the screen. Its text starts at cell 2.
struct SheetSpan { int left = 0, end = 0; };

class Layout {
public:
    // The caller supplies local time so field display is repeatable in tests.
    // Building again after an edit redoes only the paragraphs whose stamps or
    // widths changed; the result is always the same as building from nothing.
    void build(const Document& doc, const PageSetup& page, const std::tm& clock = {}, int default_tab_twips = 720);
    // Force geometry to be measured after a property-only edit, preserving cache revision identity.
    void invalidate() { page_columns_ = -1; }
    // Get ready, a little at a time, for lines being added near this one. True when done.
    bool prepare(size_t line, size_t paragraph, size_t most_moves) {
        const bool lines = lines_.prepare(line, most_moves);
        const bool columns = paragraph_columns_.prepare(paragraph, most_moves);
        const bool heights = paragraph_heights_.prepare(paragraph, most_moves);
        const bool stamps = stamps_.prepare(paragraph, most_moves);
        const bool breaks = paragraph_breaks_.prepare(paragraph, most_moves);
        const bool fields = paragraph_fields_.prepare(paragraph, most_moves);
        return lines && columns && heights && stamps && breaks && fields;
    }
    // Correct field widths after printed pagination discovers an extra page-number digit.
    bool hint_page_fields(const Document& document, size_t line, size_t page);
    // Page placement observes edits without scanning unchanged lines.
    size_t revision() const { return revision_; }
    // Earliest line replaced by the most recent build.
    size_t changed_from() const { return changed_from_; }
    // Same line count and pagination boundaries after a local edit; only source contents changed.
    bool same_page_shape() const { return same_page_shape_; }
    // Beyond this boundary line and paragraph identities survived the most recent edit.
    size_t unchanged_tail() const { return unchanged_tail_; }
    size_t edited_first() const { return edited_first_; }
    size_t edited_end() const { return edited_end_; }
    // Minimum rows kept together here, bounded by one body or column height.
    size_t keep_requirement(size_t line, size_t height) const;
    // Section geometry is cached only when Layout view asks for it.
    const SectionGeometry& section_for(size_t paragraph) const { return sections_[paragraph]; }
    // The paper under a paragraph's page, always with two cells to spare beside the text.
    SheetSpan sheet_span(size_t paragraph) const {
        constexpr int beside = 2;
        if (paragraph >= sections_.size()) return {0, widest_columns_ + 2 * beside};
        const auto& section = sections_[paragraph];
        const int whole = section.width * section.count + section.gap * (section.count - 1);
        const int paper = beside - section.left_margin;
        return {std::min(0, paper), std::max(whole + 2 * beside + (section.count == 1 ? overflow_ : 0), paper + section.paper_width)};
    }
    // Sparse running sources; ordinary documents have an empty list.
    const std::vector<size_t>& running_paragraphs() const { return running_paragraphs_; }
    const std::vector<size_t>& positioned_paragraphs() const { return positioned_paragraphs_; }
    int frame_width(const Document& doc, size_t paragraph) const { return position_width(doc, paragraph, paragraph_columns_[paragraph]); }
    // Wrap one affected body row from stored text, independent of Draft line ends.
    Line wrap_fragment(const Document&, size_t paragraph, size_t start, int width) const;
    // Resolve a paragraph boundary through the existing binary line lookup.
    size_t paragraph_line(size_t paragraph) const { return first_line_of(paragraph); }
    // Bring the Layout-only paragraph caches near the cursor before the next Enter.
    bool prepare_page_view(size_t paragraph, size_t budget) {
        return sections_.prepare(paragraph, budget) && view_field_pages_.prepare(paragraph, budget);
    }
    // Whether any date or time field is shown.
    bool shows_clock() const { return holds(ClockField); }
    // Resolve one stored character without replacing it in the document.
    // `value` is the page, or for a footnote number that number; field_value() finds the right one.
    std::u32string field_text(char32_t character, size_t value) const;
    size_t field_value(const Document& document, Position position, size_t page) const {
        return is_note_number(document[position.paragraph][position.offset]) ? note_number(document, position) : page;
    }
    // Twips in one step across the page: 144 for a screen cell, 1 for printing with real widths.
    int unit() const { return unit_; }
    // One letter's width in those steps, as it prints.
    size_t letter_width(const Document& document, size_t paragraph, size_t offset, char32_t letter) const;
    // The number a footnote's special character stands for.
    size_t note_number(const Document& document, Position position) const;

    // Page numbers are worked out only as far as somebody asks, because a change near the
    // start of a long document can move every page after it. All the questions below give
    // the right answer at any time; the first to ask about a far line does the work.
    const GapList<Line>& lines() const { settle(lines_.size()); return lines_; }
    const Line& line(size_t index) const { settle(index + 1); return lines_[index]; }
    size_t line_count() const { return lines_.size(); }
    // Whether everything is worked out, and a way to do a little more of it while nobody types.
    bool settled() const { return numbered_ >= lines_.size() && renumbered_ >= lines_.size(); }
    void settle_some(size_t lines) const { settle(std::min(numbered_, renumbered_) + lines); }
    // Totals as last known, for the status and scroll bars while the rest is worked out.
    size_t last_known_pages() const { return lines_.empty() ? 1 : lines_.back().page_number; }
    size_t last_known_rows() const { return lines_.empty() ? 0 : lines_.size() + lines_.back().page_rules; }
    int body_lines() const { return body_lines_; }
    // Stable canvas geometry keeps section changes from shifting the viewport.
    int widest_columns() const { return widest_columns_; }
    // How far lines broken as printed run past their column on the screen. It only grows while editing,
    // so that the page doesn't jump about; opening or changing the view measures it afresh.
    int overflow() const { return overflow_; }
    int text_columns() const { return widest_columns_ + overflow_; }
    bool breaks_as_printed() const { return breaks_ != nullptr; }
    // The ruler follows the cursor's section, using cached paragraph geometry.
    int columns_for(size_t paragraph) const { return paragraph_columns_[paragraph]; }

    size_t line_of(Position position) const;           // line holding a position
    // Shared forward mapping, also usable for a wrapped line's end boundary.
    size_t screen_column(size_t line, size_t offset) const;
    size_t column_of(Position position) const;         // column on that line
    Position position_at(size_t line, size_t column) const;  // nearest position
    size_t page_of(size_t index) const { return line(index).page_number; }
    size_t line_on_page(size_t index) const { return line(index).page_line; }
    size_t pages() const;

    // Rows are lines plus the rules drawn between pages, as the screen shows them.
    size_t rows() const { return lines_.empty() ? 0 : row_of(lines_.size() - 1) + 1; }
    size_t row_of(size_t index) const { return index + line(index).page_rules; }
    // Whether the document reaches this row, without counting further than that.
    bool has_row(size_t row) const { return !lines_.empty() && row_of(line_at_row(row)) >= row; }
    // The first line to show along with this one: the bar and blank space standing above it, if any.
    size_t first_shown_with(size_t index) const;
    // The line a row belongs to: its own, or the one below it when it is a page rule.
    size_t line_at_row(size_t row) const;
    // Whether a paragraph holds a page, date, time or footnote number field, whose text can change by itself.
    bool has_fields(size_t paragraph) const { return paragraph_fields_[paragraph] != 0; }

private:
    // Which changing fields a paragraph holds; both bits can be set.
    enum FieldKinds : unsigned char { PageField = 1, ClockField = 2, NoteField = 4 };
    // The fields a paragraph holds.
    static unsigned char fields_in(const Document& document, size_t paragraph);
    // The first footnote number in each paragraph, and how many notes it has. Counted afresh only
    // when a note or a section comes or goes, so that typing never looks through the document.
    struct NoteMarks { uint16_t first = 0, count = 0; };
    GapList<NoteMarks> note_marks_;
    size_t note_count_ = 0, highest_note_ = 0;
    void number_notes(const Document& document);
    // Whether any paragraph has such a field.
    bool holds(FieldKinds kind) const { return (kind == PageField ? page_field_paragraphs_ : clock_field_paragraphs_) != 0; }
    // Keep a paragraph's fields and the two counts above in step.
    void set_fields(size_t paragraph, unsigned char fields);
    size_t page_field_paragraphs_ = 0, clock_field_paragraphs_ = 0; // Paragraphs holding each kind.
    uint32_t document_version_ = 0; // The document's version() this layout was built from.
    // Expand tabs and fields without burdening ordinary text wrapping.
    template<bool Fragment = false>
    std::vector<Line> expanded_lines(const Document& document, size_t paragraph,
        const ParagraphLayout& properties, int left, int right, int first_left, size_t start = 0, int width = 0) const;
    size_t tab_width(const Document&, size_t paragraph, size_t offset, const ParagraphLayout&,
                     size_t column, size_t limit) const;
    // Build a named picture box and its caption with the existing fixed-cell measurements.
    std::vector<Line> picture_lines(const Document& document, size_t paragraph,
        const PicturePlace& picture, int left, int right) const;
    // Append one paragraph's lines, with its borders and spacing, without page numbers.
    void append_paragraph(const Document& doc, size_t paragraph_index, std::vector<Line>& lines) const;
    // Existing wrapping remains independent of the paragraph boundary keep policy.
    void append_paragraph_body(const Document& doc, size_t paragraph_index, std::vector<Line>& lines) const;
    // A following edit can move the preceding keep chain; inspect at most one page.
    size_t keep_restart(size_t line) const;
    // Whether two neighbouring boxed paragraphs share one box.
    bool joined(const Document& doc, size_t first, size_t second) const;
    // Work out each section's width and height for all paragraphs.
    void measure_sections(const Document& doc, const PageSetup& page, GapList<int>& columns, GapList<int>& heights);
    // Give the lines before `wanted` their final paragraph and page numbers.
    void settle(size_t wanted) const { if (numbered_ < wanted || renumbered_ < wanted) settle_lines(std::min(wanted, lines_.size())); }
    void settle_lines(size_t wanted) const;
    // The paragraph a line belongs to, settled or not.
    size_t paragraph_of(size_t index) const { return lines_[index].paragraph + (index < renumbered_ ? 0 : renumber_by_); }
    // The first line of this or a later paragraph.
    size_t first_line_of(size_t paragraph) const;
    // Redo only what changed since the last build. False if too much differs for that.
    bool update(const Document& doc, const PageSetup& page);
    // Build one pagination pass; the second pass uses the first pass's page hints.
    void build_pass(const Document& doc, const PageSetup& page);
    size_t revision_ = 0; // Monotonic edit identity for the page cache.
    size_t unchanged_tail_ = static_cast<size_t>(-1);
    bool same_page_shape_ = false;
    size_t edited_first_ = 0, edited_end_ = 0;
    size_t changed_from_ = 0; // First changed wrapped line in that revision.
    int layout_width_ = 0; // Scale used by the current wrapped lines.
    std::vector<size_t> positioned_paragraphs_; // Sparse, maintained only over edited paragraphs.
    void update_positions(const Document&, size_t before, size_t old_end, size_t new_end);
    int position_width(const Document&, size_t paragraph, int column_width) const;
    std::vector<size_t> running_paragraphs_; // Only running text; adjusted locally when paragraphs split or join.
    // Update sparse running sources in the replaced paragraph interval.
    void update_running(const Document& document, size_t before, size_t old_end, size_t new_end);
    GapList<SectionGeometry> sections_; // Cached section facts for Layout view only.
    mutable const PrinterDescription* printer_ = nullptr; // Whose letter widths are used; none for the screen.
    mutable int unit_ = 144;
    std::shared_ptr<const PrinterDescription> breaks_; // Decides the screen's line breaks, if set.
    class PrintedMeasure; // While one exists, this layout measures as if for printing.
    int overflow_ = 0;
    void measure_overflow(const std::vector<Line>& lines);
    // A paragraph's lines, broken as printed but placed in screen cells.
    std::vector<Line> lines_as_printed(const Document& document, size_t paragraph, const ParagraphLayout& properties, int left, int first_left) const;
    // The last character format looked up, since most neighbours share it.
    struct KnownLook {
        size_t paragraph = static_cast<size_t>(-1);
        uint32_t format = 0;
        int font = 0, half_points = 24;
        bool bold = false, italic = false, capitals = false, small_capitals = false;
    };
    mutable KnownLook known_look_;
    // How far a character reaches: one cell on the screen, its real width in print.
    size_t reach(const Document& document, size_t paragraph, size_t offset) const;
    size_t reach(const Document& document, size_t paragraph, size_t offset, const std::u32string& shown) const;
    // Rows a line needs above its own for letters taller than one row.
    int extra_rows(const Document& document, const Line& line) const;
    std::tm clock_{}; // One clock snapshot for the entire layout.
    mutable int tab_cells_ = 5; // Half-inch fallback at ten cells per inch.
    GapList<std::vector<size_t>> view_field_pages_; // Printed field widths follow paragraph edits locally.
    std::vector<std::vector<size_t>> field_pages_; // First-pass pages indexed by stored offset.
    // Numbers inside the lines may still be waiting to be brought up to date: see settle().
    mutable GapList<Line> lines_;
    mutable size_t numbered_ = 0;   // Lines before this one have their page numbers.
    mutable size_t renumbered_ = 0; // Lines before this one have their paragraph numbers.
    mutable size_t renumber_by_ = 0; // What the others must add; wraps round to subtract.
    mutable size_t changed_until_ = 0; // No line from here on was changed since pages were last counted.
    int body_lines_ = 54;
    int widest_columns_ = 65; // Widest section, independent of cursor position.
    GapList<unsigned char> section_starts_; // Start policy measured alongside the existing section widths.
    GapList<int> paragraph_columns_; // Constant-time section width for screen drawing.
    GapList<int> paragraph_twips_; // The same width as stored, for breaking lines as printed.
    GapList<int> paragraph_heights_; // Section text height for long-column page counting.
    GapList<uint32_t> stamps_; // The paragraph stamps this layout was built from.
    GapList<unsigned char> paragraph_breaks_; // Whether each paragraph held a section break then.
    int page_columns_ = 0, page_lines_ = 0; // The page setup it was built for.
    // The final section belongs to no paragraph, so its size is compared separately.
    SectionProperties final_properties_; // Layout also detects count, spacing and start changes.
    int final_width_ = 0, final_height_ = 0; // In twips; -1 when the page setup decides.
    GapList<unsigned char> paragraph_fields_; // FieldKinds of each paragraph.
    size_t first_note_ = 0; // Paragraph under the footnote divider; the paragraph count if none.
};

// How a character is drawn on screen. Word's control characters get symbols
// that also exist in DOS code page 437; fields (page number, date...) show
// as a bullet here; Layout expands recognised fields. Everything else is drawn as itself.
char32_t display_char(char32_t character, bool special_field);

// Apply display preferences to one cell without changing the stored character's width.
char32_t display_char(char32_t character, bool special_field, const ViewSettings& settings);

// A fixed-pitch ruler in page coordinates; callers clip it with the document scroll offset.
std::u32string ruler_text(int columns, const FormatBytes& paragraph = {});

// Lines of one paragraph at a given width: break after the last space that
// fits (spaces may hang past the edge), or split a word longer than a line. A
// page or section break gets a line to itself, as it is drawn as a rule.
std::vector<Line> wrap(const std::u32string& text, size_t paragraph, size_t width);

}  // namespace ep
