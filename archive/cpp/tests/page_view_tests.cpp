// Made-up text exercises printed placement independently of the screen and sample files.
#include "core/page_view.hpp"
#include "core/editor.hpp"
#include "core/settings.hpp"
#include <cstdlib>
#include <iostream>
#include <random>
#include <stdexcept>

namespace {
// Fail with a useful label even in builds where standard assertions are disabled.
void require(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

// Make small pages so column and page transitions are easy to check exactly.
ep::Document document_with(unsigned columns, int width, int height, size_t letters) {
    ep::Document document;
    document.insert({}, std::u32string(letters, U'a'));
    document.has_final_section = true;
    document.final_section.columns = columns;
    document.final_section.column_width = static_cast<uint16_t>(width * 144);
    document.final_section.text_height = static_cast<uint16_t>(height * 240);
    document.final_section.column_spacing = 288;
    return document;
}

// Read every placement for comparison with an independent rebuild.
std::vector<ep::PageLine> placements(ep::PageView& pages, const ep::Document& document, const ep::Layout& layout) {
    std::vector<ep::PageLine> result;
    for (size_t line = 0; line < layout.line_count(); ++line) result.push_back(pages.locate(line, document, layout));
    return result;
}

// A paragraph flows through columns, balances at the end, and continues on further pages.
void column_flow() {
    const ep::PageSetup setup{.layout_width = 1};
    for (unsigned count : {1u, 2u, 4u}) {
        for (int width : {1, 7, 24}) {
            auto document = document_with(count, width, 5, static_cast<size_t>(width * 17));
            ep::Layout layout;
            layout.build(document, setup);
            ep::PageView pages;
            const auto all = placements(pages, document, layout);
            require(all.size() >= 17, "long paragraph retained");
            for (const auto& place : all) {
                require(place.width == width, "stored width");
                require(place.left >= 2 && place.left < 2 + static_cast<int>(count) * (width + 2), "column range");
                require(place.row >= (place.page - 1) * 9 + 1, "page top");
                require(place.row <= (place.page - 1) * 9 + 5, "page bottom");
            }
            require(pages.known_pages() == (all.size() + count * 5 - 1) / (count * 5), "page count");
            for (size_t index = 0; index < all.size(); ++index) {
                require(pages.vertical_target(index, true, document, layout) == std::min(index + 1, all.size() - 1),
                        "down crosses columns and pages");
                require(pages.vertical_target(index, false, document, layout) == (index ? index - 1 : 0),
                        "up reverses columns and pages");
            }
            const auto forward = pages.screen_target(0, 9, document, layout);
            require(forward > 0, "screen down advances");
            require(pages.screen_target(forward, -9, document, layout) == 0, "screen back returns");
        }
    }
    auto document = document_with(4, 5, 12, 40);
    ep::Layout layout;
    layout.build(document, setup);
    ep::PageView pages;
    const auto all = placements(pages, document, layout);
    require(all[2].left > all[1].left && all[2].row == all[0].row, "completed columns balanced");
}

// Same-page section endings balance before a differently sized section begins.
void sections() {
    for (unsigned start : {0u, 1u, 2u, 3u, 4u}) {
        auto document = document_with(2, 8, 12, 8);
        ep::SectionProperties first = document.final_section;
        first.columns = 4;
        first.column_width = 4 * 144;
        const auto marker = document.import_section(first);
        document.insert({0, 8}, std::u32string(1, marker));
        const auto next = document.split({0, 9});
        document.insert(next, U"following section text");
        document.final_section.break_kind = start;
        ep::Layout layout;
        layout.build(document, ep::PageSetup{.layout_width = 1});
        ep::PageView pages;
        const auto all = placements(pages, document, layout);
        const auto following = pages.locate(layout.line_of(next), document, layout);
        require(all.front().width == 4 && following.width == 8, "different section widths");
        if (!start) require(following.page == 1 && following.row > all.front().row, "continuous section");
        else if (start == 1) require(following.page == 1 && following.left > all.front().left, "new-column section");
        else require(following.page > 1, "new-page section");
        if (start == 3) {
            require(following.page % 2 == 1, "odd section");
            require(pages.screen_target(0, 20, document, layout) == layout.line_of(next), "page movement skips blank odd sheet");
        }
        if (start == 4) require(following.page % 2 == 0, "even section");
    }
}

// Every incremental result must match a cache and wrapper built from nothing.
void random_edits() {
    auto document = document_with(3, 11, 7, 900);
    auto first_section = document.final_section;
    first_section.columns = 2;
    first_section.column_width = 9 * 144;
    document.insert({0, 150}, std::u32string(1, document.import_section(first_section)));
    document.split({0, 151});
    auto middle_section = document.final_section;
    middle_section.columns = 4;
    middle_section.column_width = 5 * 144;
    document.insert({1, 250}, std::u32string(1, document.import_section(middle_section)));
    document.split({1, 251});
    ep::Layout layout;
    ep::PageView pages;
    const ep::PageSetup setup{.layout_width = 1};
    std::mt19937 random(81293);
    for (size_t edit = 0; edit < 4000; ++edit) {
        const size_t paragraph = random() % document.size();
        const size_t offset = random() % (document[paragraph].size() + 1);
        const ep::Position position{paragraph, offset};
        switch (random() % 5) {
            case 0: document.split(position); break;
            case 1: document.erase_at(position); break;
            case 2: document.erase_before(position); break;
            default: document.insert(position, U"sample "); break;
        }
        layout.build(document, setup);
        pages.sync(layout);
        ep::Layout fresh;
        fresh.build(document, setup);
        ep::PageView fresh_pages;
        require(placements(pages, document, layout) == placements(fresh_pages, document, fresh), "random incremental mismatch");
    }
}

// Hard column breaks use stored character 14; idle work must stop at a page boundary.
void breaks_and_lazy_pages() {
    auto document = document_with(2, 8, 4, 600);
    document.insert({0, 3}, U"\16");
    ep::Layout layout;
    const ep::PageSetup setup{.layout_width = 1};
    layout.build(document, setup);
    ep::PageView pages;
    const auto next = pages.locate(layout.line_of({0, 4}), document, layout);
    require(next.left > 2 && next.row == 1, "explicit column break");
    require(pages.known_pages() == 1 && !pages.settled(layout), "visible page only");
    pages.settle_some(document, layout);
    require(pages.known_pages() == 2 && !pages.settled(layout), "one idle page");
    auto full_page = document_with(2, 8, 4, 64);
    full_page.insert({0, 64}, U"\fafter");
    ep::Layout full_layout;
    full_layout.build(full_page, setup);
    ep::PageView full_pages;
    require(full_pages.locate(full_layout.line_of({0, 65}), full_page, full_layout).page == 2,
            "hard break after exactly full page");
    document.final_section.columns = 3;
    document.final_section.column_spacing = 144;
    layout.build(document, setup);
    ep::Layout fresh;
    fresh.build(document, setup);
    ep::PageView fresh_pages;
    require(placements(pages, document, layout) == placements(fresh_pages, document, fresh), "geometry invalidates cache");
}

// A picture placed at the bottom right, as in Word's own NEWS.DOC, remains reachable in both directions.
void floating_picture() {
    ep::ParagraphData figure;
    figure.text = U".G.ILLUSTRATION.SCR;1.0\";0.5\";Capture\vcaption";
    figure.char_formats.assign(figure.text.size(), {});
    for (size_t offset = 0; offset < 3; ++offset)
        figure.char_formats[offset] = ep::character_change({}, ep::CharacterField::Hidden, 1);
    figure.para_format = ep::position_change({}, {-82, 1, -73, 0, -93, 240}); // Right and Bottom of the margins, as wide as the picture.
    ep::ParagraphData body;
    body.text = std::u32string(400, U'a');
    ep::Document document(std::vector<ep::ParagraphData>{figure, body});
    document.has_final_section = true;
    document.final_section.columns = 2;
    document.final_section.column_width = 20 * 144;
    document.final_section.text_height = 30 * 240;
    ep::Layout layout;
    layout.build(document, ep::PageSetup{.layout_width = 1});
    ep::PageView pages;
    const size_t figure_line = layout.line_of({0, 0});
    const size_t body_line = layout.line_of({1, 0});
    const auto picture = pages.locate(figure_line, document, layout);
    const auto text = pages.locate(body_line, document, layout);
    require(picture.left > text.left && picture.row > text.row, "picture at last column foot");
    const size_t preceding = pages.vertical_target(figure_line, false, document, layout);
    require(preceding > figure_line, "visual up differs from stored order");
    require(pages.vertical_target(preceding, true, document, layout) == figure_line, "picture reachable going down");
}

// Page-number fields acquire their printed digit width through bounded idle work.
void printed_fields() {
    ep::ParagraphData paragraph;
    paragraph.text = std::u32string(1100, U'a') + U"\1";
    paragraph.char_formats.assign(paragraph.text.size(), {});
    paragraph.char_formats.back() = ep::FormatBytes(4, '\0');
    paragraph.char_formats.back()[3] = 0x40; // Word CHP special-field bit, as used by Draft.
    ep::Document document(std::vector<ep::ParagraphData>{paragraph});
    document.has_final_section = true;
    document.final_section.column_width = 10 * 144;
    document.final_section.text_height = 4 * 240;
    ep::Layout layout;
    layout.build(document, ep::PageSetup{.layout_width = 1});
    ep::PageView pages;
    size_t passes = 0;
    while (true) {
        while (!pages.settle_some(document, layout)) {}
        if (pages.adjust_fields(document, layout, 60)) break;
        require(++passes < 100, "field widths converge");
    }
    const size_t index = layout.line_of({0, 1100});
    require(pages.locate(index, document, layout).page >= 10, "field on double-digit page");
    require(layout.screen_column(index, 1101) - layout.screen_column(index, 1100) == 2, "printed field width");
    require(document[0] == paragraph.text, "field preserves stored text");
}

// Empty and malformed dimensions must still provide a cursor position and make progress.
void limits_and_settings() {
    for (unsigned count : {0u, 255u}) {
        auto document = document_with(count, 0, 0, 0);
        ep::Layout layout;
        layout.build(document, ep::PageSetup{.layout_width = 1});
        ep::PageView pages;
        require(pages.locate(0, document, layout).page == 1, "empty document page");
        document.final_section.column_width = 65535;
        document.final_section.text_height = 65535;
        layout.build(document, ep::PageSetup{.layout_width = 200});
        pages.sync(layout);
        require(pages.locate(0, document, layout).width > 0, "absurd dimensions");
    }
    auto settings = ep::parse_settings("future_setting = yes\nlayout = on\n");
    require(settings.view.layout, "view setting parsed");
    require(ep::format_settings(settings).find("future_setting = yes") != std::string::npos, "unknown setting retained");
    require(!ep::parse_settings("").view.layout, "first view Draft");
}

// A window may be any size, but the page keeps its printed width and its line breaks.
void printed_width() {
    std::u32string words;
    for (int number = 0; number < 60; ++number) words += U"some words to wrap ";
    ep::Document plain(std::vector<ep::ParagraphData>{{words, {}, {}, {}}});
    const auto sections = document_with(2, 0, 0, 0);
    for (const auto& document : {plain, sections}) {
        ep::Layout printed;
        printed.build(document, ep::PageSetup{.layout_width = 1});
        for (const int asked : {76, 104, 156, 400}) {
            ep::Layout other;
            other.build(document, ep::PageSetup{.layout_width = asked});
            require(other.line_count() == printed.line_count(), "same number of lines at every size");
            for (size_t line = 0; line < std::min(other.line_count(), printed.line_count()); ++line)
                require(other.line(line).start == printed.line(line).start && other.line(line).length == printed.line(line).length,
                        "same line breaks at every size");
        }
    }
    ep::Layout draft, layout;
    draft.build(plain, ep::PageSetup{});
    layout.build(plain, ep::PageSetup{.layout_width = 1});
    require(draft.line_count() == layout.line_count(), "Layout breaks lines where Draft does");
}

// Editor movement in reading order crosses columns and reverses without losing text positions.
void editing() {
    ep::Editor editor;
    editor.view_width(1);
    editor.type(std::u32string(10000, U'a'));
    editor.doc_start();
    for (size_t step = 0; step < 120; ++step) editor.down();
    const auto later = editor.cursor();
    require(editor.page_number() > 1, "cursor crosses pages");
    for (size_t step = 0; step < 120; ++step) editor.up();
    require(editor.cursor() == ep::Position{}, "cursor reverses pages");
    editor.page_down(30);
    require(editor.cursor() > ep::Position{} && editor.cursor() < later, "screen movement");
    editor.select(true);
    editor.right();
    editor.type(U'z');
    editor.enter();
    editor.backspace();
    editor.undo();
    editor.redo();
    const auto retained = editor.cursor();
    editor.view_width(0);
    require(editor.cursor() == retained, "switch keeps cursor");
}

// Scrolling back up to a line also shows the bar and space above it, and the paper's edge.
void rows_above_text() {
    ep::ParagraphData boxed;
    boxed.text = U"Invented title";
    boxed.para_format.assign(20, '\0');
    boxed.para_format[12] = static_cast<char>(480 & 255); // Two lines of space before: 480 twips.
    boxed.para_format[13] = static_cast<char>(480 >> 8);
    boxed.para_format[16] = 16; // Box border.
    ep::ParagraphData plain;
    plain.text = U"Plain text";
    const ep::Document document(std::vector<ep::ParagraphData>{boxed, plain, boxed});
    ep::Layout layout;
    layout.build(document, ep::PageSetup{.layout_width = 1});
    ep::PageView pages;
    // Bar, two blank rows, then the title: nothing above it may stay hidden.
    const size_t title = layout.line_of({0, 0});
    require(title == 3 && layout.first_shown_with(title) == 0, "title brings its bar and space");
    require(pages.locate(title, document, layout).row == 4, "title below the paper's edge");
    require(pages.top_row(title, document, layout) == 0, "top of the page fully shown");
    // Ordinary text brings nothing, not even the bar that closes the box above it.
    const size_t text = layout.line_of({1, 0});
    require(layout.first_shown_with(text) == text, "plain text stands alone");
    require(pages.top_row(text, document, layout) == pages.locate(text, document, layout).row, "plain row alone");
    // Further down the page the bar still comes along, without the paper's edge.
    const size_t second = layout.line_of({2, 0});
    require(layout.first_shown_with(second) + 3 == second, "later box keeps its bar");
    require(pages.top_row(second, document, layout) + 3 == pages.locate(second, document, layout).row, "later box in Layout");
}
}

namespace {
// Pages that end early leave more empty paper than one press of Page Down covers.
void short_pages() {
    for (const auto kind : {ep::BreakKind::Page, ep::BreakKind::NextPage, ep::BreakKind::OddPage}) {
        ep::Editor editor;
        editor.view_width(65);
        for (const char32_t* words : {U"one", U"two", U"three"}) {
            editor.type(words);
            editor.enter();
            editor.type(words);
            if (editor.page_number() < (kind == ep::BreakKind::OddPage ? 5u : 3u)) editor.insert_break(kind);
        }
        const size_t last_page = editor.page_number(), last_line = editor.line();
        for (const size_t rows : {5u, 28u, 200u}) {
            editor.place_cursor({0, 0});
            size_t presses = 0;
            for (size_t before = editor.line() + 1; editor.line() != before && presses < 50; ++presses) {
                before = editor.line();
                editor.page_down(rows);
                require(editor.line() >= before, "Page Down never goes back");
            }
            require(editor.page_number() == last_page && editor.line() == last_line, "Page Down reaches the end of the text");
            for (size_t before = editor.line() + 1; editor.line() != before; ) {
                before = editor.line();
                editor.page_up(rows);
                require(editor.line() <= before, "Page Up never goes forward");
            }
            require(editor.line() == 0, "Page Up reaches the start of the text");
        }
    }
}
}

namespace {
// Real edit history on a small newsletter: retained rectangles must agree after
// typing, joins, splits, formatting and undo, including edits beside an obstacle.
void framed_reuse() {
    ep::ParagraphData frame;
    frame.text = U"Title";
    frame.para_format = ep::position_change({}, {-80, 1, -71, 0, 6 * 144, 0});
    ep::ParagraphData body;
    body.text = U"one two three four five six seven eight nine ten eleven twelve";
    ep::Document document(std::vector<ep::ParagraphData>{frame, body, body, body});
    document.has_final_section = true;
    document.final_section.columns = 4;
    document.final_section.column_width = 12 * 144;
    document.final_section.text_height = 20 * 240;
    ep::Layout layout;
    ep::PageView pages;
    const ep::PageSetup setup{.layout_width = 1};
    const auto compare = [&] {
        layout.build(document, setup);
        ep::Layout fresh;
        fresh.build(document, setup);
        ep::PageView rebuilt;
        size_t row = 0;
        while (true) {
            const auto& actual = pages.at_row(row, document, layout);
            const auto& expected = rebuilt.at_row(row, document, fresh);
            require(actual.lines == expected.lines && actual.next == expected.next &&
                actual.next_offset == expected.next_offset && actual.next_spacing == expected.next_spacing,
                "framed reuse differs from fresh page");
            if (actual.next >= layout.line_count()) break;
            row = actual.top + static_cast<size_t>(actual.height + 4);
        }
    };
    compare();
    size_t fragment_reuses = 0;
    for (size_t offset = 0; offset < body.text.size(); ++offset) {
        const auto saved = document.stored_paragraph(1);
        document.insert({1, offset}, U"z");
        ep::layout_work() = {};
        compare();
        const auto work = ep::layout_work();
        if (work.reused_pages) {
            // The independent rebuild also contributes counts; measure again alone.
            document.restore(1, 1, {saved});
            compare();
            document.insert({1, offset}, U"z");
            layout.build(document, setup);
            ep::layout_work() = {};
            (void)pages.locate(ep::Position{1, offset}, document, layout);
            const auto local = ep::layout_work();
            require(local.placed_lines == 0 && local.wrapped_fragments <= 8, "letter rebuilt a stable page");
            if (local.wrapped_fragments) ++fragment_reuses;
        }
        document.restore(1, 1, {saved});
        compare();
    }
    require(fragment_reuses > 0, "fragment reuse was exercised");
    std::mt19937 random(19041);
    for (size_t step = 0; step < 400; ++step) {
        const size_t paragraph = random() % document.size();
        const ep::Position position{paragraph, random() % (document[paragraph].size() + 1)};
        const auto saved = document.stored_paragraph(paragraph);
        const size_t old_size = document.size();
        switch (random() % 5) {
            case 0: document.insert(position, U"z"); break;
            case 1: document.erase_before(position); break;
            case 2: document.split(position); break;
            case 3: document.set_para_format(paragraph, ep::position_change(document.para_format(paragraph),
                {-80, 1, static_cast<int>(random() % 4) * 240, 0, 6 * 144, 0})); break;
            default: document.set_para_format(paragraph, {}); break;
        }
        compare();
        // Undo single-paragraph edits and splits through the document history API.
        if (document.size() >= old_size) {
            document.restore(paragraph, document.size() - old_size + 1, {saved});
            compare();
        }
    }
}
}

namespace {
// Pages laid out before the document had its first positioned paragraph must still
// answer Up and Down after one is added on a later page.
void moving_before_first_frame() {
    std::vector<ep::ParagraphData> paragraphs(150);
    for (auto& paragraph : paragraphs) paragraph.text = U"line";
    ep::Document document(std::move(paragraphs));
    const ep::PageSetup setup{.layout_width = 1};
    ep::Layout layout;
    ep::PageView pages;
    layout.build(document, setup);
    (void)pages.locate(ep::Position{149, 0}, document, layout);
    document.set_para_format(140, ep::position_change({}, {-82, 1, -71, 0, 6 * 144, 0}));
    layout.build(document, setup);
    ep::Position position{3, 0};
    position = pages.move(position, 1, 0, false, document, layout);
    require(position == ep::Position{4, 0}, "Down on a page older than the first frame");
    position = pages.move(position, -1, 0, false, document, layout);
    require(position == ep::Position{3, 0}, "Up on a page older than the first frame");
}
}

// Independent test executable is registered with CTest beside the existing core suite.
int main() {
    try {
        column_flow();
        sections();
        random_edits();
        breaks_and_lazy_pages();
        floating_picture();
        printed_fields();
        limits_and_settings();
        printed_width();
        editing();
        rows_above_text();
        short_pages();
        framed_reuse();
        moving_before_first_frame();
        std::cout << "page view tests passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
