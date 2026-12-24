// Running text: byte preservation, mixed selections, repeats and local editing.
#include "core/editor.hpp"
#include "core/textio.hpp"
#include <random>
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace {
using namespace ep;
// Keep each failed behavior readable in the existing test runner.
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
// Create two running sources and enough body text to span several pages.
void make_document(Editor& editor) {
    editor.type(U"Heading"); editor.enter(); editor.type(U"Footing");
    for (size_t paragraph = 0; paragraph < 125; ++paragraph) {
        editor.enter(); editor.type(U"Body words for repeated page testing.");
    }
    editor.place_cursor({0,0});
    HeaderPatch header; header[0] = 1; header[1] = 1; header[2] = 1; header[3] = 0; header[4] = 720;
    editor.format_header_footer(header);
    editor.place_cursor({1,0});
    HeaderPatch footer; footer[0] = 2; footer[1] = 1; footer[2] = 0; footer[3] = 1; footer[4] = 720;
    editor.format_header_footer(footer);
    editor.view_width(76);
}
// Fresh and incremental placement must agree even after source paragraphs move or split.
void compare(Editor& editor) {
    Layout fresh; fresh.build(editor.document(), editor.page());
    PageView pages;
    require(fresh.line_count() == editor.layout().line_count(), "running line count");
    for (size_t line = 0; line < fresh.line_count(); ++line) {
        const auto actual = editor.page_view().locate(line, editor.document(), editor.layout());
        const auto expected = pages.locate(line, editor.document(), fresh);
        require(actual == expected, "running incremental source mapping");
        require(editor.page_view().at_row(actual.row, editor.document(), editor.layout()).running ==
                pages.at_row(expected.row, editor.document(), fresh).running, "running incremental repetitions");
    }
}
// Preserve every non-running flag, including all short prefixes and styled paragraphs.
void bytes_and_validation() {
    HeaderPatch header; header[0] = 1; header[1] = 1; header[2] = 1; header[3] = 0;
    for (size_t length = 0; length <= 108; ++length) {
        FormatBytes before(length, static_cast<char>(0xA0));
        const auto after = header_change(before, header);
        require(header_value(after, HeaderField::Kind) == 1, "header kind");
        for (size_t offset = 0; offset < length; ++offset)
            require(offset == 16 ? (static_cast<unsigned char>(after[offset]) & 240) ==
                    (static_cast<unsigned char>(before[offset]) & 240) : after[offset] == before[offset], "running unrelated bytes");
        require(header_change(after, header) == after, "running no-op");
    }
    HeaderPatch kind_only; kind_only[0] = 1;
    require(header_value(header_change({}, kind_only), HeaderField::First) == 1 &&
            header_value(header_change({}, kind_only), HeaderField::Odd) == 1 &&
            header_value(header_change({}, kind_only), HeaderField::Even) == 1, "new mixed source defaults to all pages");
    HeaderPatch existing; existing[0] = 2; existing[1] = 0; existing[2] = 1; existing[3] = 0;
    const auto before_kind = header_change({}, existing);
    require(header_value(header_change(before_kind, kind_only), HeaderField::First) == 0 &&
            header_value(header_change(before_kind, kind_only), HeaderField::Even) == 0, "mixed kind preserves existing page choices");
    Editor editor; editor.type(U"text");
    HeaderPatch invalid = header; invalid[4] = 70000;
    bool refused = false;
    try { editor.format_header_footer(invalid); } catch (const std::invalid_argument&) { refused = true; }
    require(refused && editor.document().para_format(0).empty(), "running atomic validation");
}
// First overrides parity; running text does not occupy body rows and footer coordinates use the top.
void pages_and_storage() {
    Editor editor; make_document(editor);
    auto& pages = editor.page_view();
    const auto& first = pages.at_row(0, editor.document(), editor.layout());
    require(first.running.size() == 2 && first.running[0].row == 3 && first.running[1].row == 63, "first running positions");
    require(pages.locate(editor.layout().line_of({2,0}), editor.document(), editor.layout()).row == 6, "body starts independently");
    const size_t second_top = first.top + static_cast<size_t>(first.height + 4);
    const auto second = pages.at_row(second_top, editor.document(), editor.layout());
    require(second.running.size() == 1 && editor.layout().line(second.running[0].line).paragraph == 1, "even footer only");
    const auto third = pages.at_row(second.top + static_cast<size_t>(second.height + 4), editor.document(), editor.layout());
    require(third.running.size() == 1 && editor.layout().line(third.running[0].line).paragraph == 0, "odd header only");
    editor.place_cursor({0,0}); editor.place_cursor({1,0}, true);
    require(!editor.header_footer_values()[0] && !editor.header_footer_values()[2], "mixed running fields");
    HeaderPatch distance; distance[4] = 1440;
    editor.format_header_footer(distance);
    require(editor.document().final_section.header_top == 1440 && editor.document().final_section.footer_top == 14400, "mixed kind distance conversion");
    editor.undo(); editor.redo(); compare(editor);
    require(editor.page_view().at_row(0, editor.document(), editor.layout()).body_top == 7,
            "header reserves space when it reaches the body");
    size_t lost = 0; WordInfo info;
    const auto saved = parse_word(format_word(editor.document(), info, lost), info);
    require(lost == 0 && saved.final_section.header_top == 1440 && saved.final_section.footer_top == 14400, "running section roundtrip");
    require(saved.para_format(0) == editor.document().para_format(0) && saved.para_format(1) == editor.document().para_format(1), "running PAP roundtrip");
    editor.place_cursor({0,0}); editor.place_cursor({1,0}, true);
    HeaderPatch body; body[0] = 0; editor.format_header_footer(body);
    require(editor.layout().running_paragraphs().empty(), "return to body");
    editor.undo(); compare(editor);
    editor.place_cursor({2,0});
    SectionPatch columns; columns[static_cast<size_t>(SectionField::Columns)] = 2;
    editor.format_section(columns);
    require(editor.layout().columns_for(0) > editor.layout().columns_for(2), "header spans columns");
    compare(editor);
}
// OCTOBER's first paragraph is a Word-written odd/even footer, excluded from its first page.
void sample_flags() {
    const auto path = std::filesystem::path(EP_FORMAT_SAMPLES) / "OCTOBER.DOC";
    if (!std::filesystem::exists(path)) { std::cout << "SKIPPED: no Header/Footer sample OCTOBER.DOC\n"; return; }
    WordInfo info;
    auto document = parse_word(read_file(path.string()), info);
    const auto before = document.paragraph_data(0);
    require(before.para_format.size() > 16 && (static_cast<unsigned char>(before.para_format[16]) & 15) == 7,
            "OCTOBER sample running flags");
    HeaderPatch first; first[1] = 1;
    document.set_para_format(0, header_change(before.para_format, first));
    size_t lost = 0;
    const auto saved = parse_word(format_word(document, info, lost), info);
    auto expected = before;
    expected.para_format = header_change(before.para_format, first);
    require(!lost && saved.paragraph_data(0) == expected, "sample footer edit preserves text and unrelated data");
}

// Bytes Word 5.5 stored on 2026-12-24 for a header with its own defaults, then with Edge of Paper chosen.
void lines_up_like_word() {
    HeaderPatch header; header[0] = 1; header[1] = 0; header[2] = 1; header[3] = 1;
    const auto usual = header_change({}, header);
    require(usual.size() == 17 && usual[1] == 0x20 && usual[16] == 6, "a new header lines up with the margin, as in Word");
    HeaderPatch edge; edge[static_cast<size_t>(HeaderField::FromEdge)] = 1;
    const auto moved = header_change(usual, edge);
    require(moved[1] == 0 && moved[16] == 6 && header_value(moved, HeaderField::FromEdge) == 1, "edge of paper");
    HeaderPatch footer; footer[0] = 2;
    require(header_value(header_change(moved, footer), HeaderField::FromEdge) == 1, "a header at the edge stays there");
    require(header_change({}, edge).empty(), "body text has no place to line up with");
    HeaderPatch body; body[0] = 0;
    require(!(header_change(usual, body)[1] & 0x20), "body text again");
    // On the page, text from the edge moves out by the margin, as far as its own indent leaves room.
    Editor editor; make_document(editor);
    editor.place_cursor({0, 0});
    ParagraphPatch indent; indent[static_cast<size_t>(ParagraphField::Left)] = 720;
    editor.format_paragraph(indent);
    const int before = editor.page_view().at_row(0, editor.document(), editor.layout()).running[0].left;
    editor.format_header_footer(edge);
    require(editor.page_view().at_row(0, editor.document(), editor.layout()).running[0].left == before - 5, "edge header moves out");
    compare(editor);
    editor.undo();
    require(editor.page_view().at_row(0, editor.document(), editor.layout()).running[0].left == before, "undo moves it back");
}

// Random typing and paragraph splits before and inside sources exercise sparse cache maintenance.
void random_edits() {
    Editor editor; make_document(editor);
    std::mt19937 random(0x48454144);
    for (size_t operation = 0; operation < 180; ++operation) {
        editor.place_cursor({random() % editor.document().size(), 0});
        if (operation % 4 == 0) editor.enter(); else editor.type(U"added ");
        compare(editor);
        if (operation % 9 == 0) { editor.undo(); compare(editor); editor.redo(); compare(editor); }
    }
}
} // namespace
// Called by the existing Format CTest executable.
void format_header_footer_tests() {
    bytes_and_validation(); pages_and_storage(); sample_flags(); lines_up_like_word(); random_edits();
}
