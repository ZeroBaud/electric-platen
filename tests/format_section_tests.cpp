// Section settings: history, mixed selections, storage and incremental layout.
#include "core/editor.hpp"
#include "core/textio.hpp"
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <random>
#include <stdexcept>

namespace {
using namespace ep;
// Keep failures visible on DOS, through the format runner's stdout handler.
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
// Make a single edited field, leaving all mixed fields alone.
SectionPatch patch(SectionField field, int value) {
    SectionPatch result;
    result[static_cast<size_t>(field)] = value;
    return result;
}
// Capture named properties independently of marker pool identities.
std::vector<SectionProperties> sections(const Document& document) {
    std::vector<SectionProperties> result;
    for (size_t paragraph = 0; paragraph < document.size(); ++paragraph)
        for (char32_t character : document[paragraph])
            if (is_section_break(character)) result.push_back(document.section_format(character));
    if (document.has_final_section) result.push_back(document.final_section);
    return result;
}
// Compare fresh wrapping and printed placement after edits and history operations.
void compare(Editor& editor) {
    Layout rebuilt;
    rebuilt.build(editor.document(), editor.page());
    const auto& actual = editor.layout();
    require(actual.line_count() == rebuilt.line_count(), "section line count");
    PageView pages;
    for (size_t line = 0; line < actual.line_count(); ++line) {
        const auto& cached = actual.line(line);
        const auto& fresh = rebuilt.line(line);
        require(cached.paragraph == fresh.paragraph && cached.start == fresh.start && cached.length == fresh.length &&
            cached.page_number == fresh.page_number && cached.page_line == fresh.page_line, "section wrapped rows");
        if (editor.page().layout_width)
            require(editor.page_view().locate(line, editor.document(), actual) ==
                pages.locate(line, editor.document(), rebuilt), "section printed rows");
    }
}
// Each field has its own round trip, Undo and Redo, including a document with no properties.
void every_field() {
    const std::array<int, 10> values = {2, 3, 720, 7, 4, 1, 2, 5, 240, 1};
    for (size_t field = 0; field < values.size(); ++field) {
        Editor editor;
        editor.type(U"body text");
        const auto original = editor.section_values();
        editor.format_section(patch(static_cast<SectionField>(field), values[field]));
        const auto expected = editor.section_values();
        require(expected[field] == values[field], "section field applied");
        editor.undo();
        require(editor.section_values() == original && !editor.document().has_final_section, "section Undo restores absence");
        editor.redo();
        require(editor.section_values() == expected, "section Redo");
        const std::string path = "format-section-roundtrip.doc";
        editor.save(path, Editor::FileFormat::Word);
        Editor loaded;
        const auto notice = loaded.load(path);
        std::remove(path.c_str());
        require(notice.empty() && sections(loaded.document()) == sections(editor.document()), "section disk roundtrip");
        editor.format_section({});
        editor.format_section(patch(static_cast<SectionField>(field), values[field]));
        editor.undo();
        require(!editor.document().has_final_section, "section no-op history");
    }
}
// A section made just now can be formatted and saved at once, even while it is empty.
void empty_last_section() {
    Editor editor;
    editor.type(U"text");
    editor.insert_break(BreakKind::NextPage);
    editor.format_section(patch(SectionField::Columns, 2));
    require(editor.document().final_section.columns == 2 && editor.section_values()[1] == 2, "an empty section takes columns");
    const std::string path = "format-section-empty.doc";
    editor.save(path, Editor::FileFormat::Word);
    Editor empty;
    empty.load(path);
    require(sections(empty.document()) == sections(editor.document()), "an empty last section is saved");
    editor.type(U"more");
    require(editor.save(path, Editor::FileFormat::Word).empty(), "with text nothing is lost");
    Editor loaded;
    loaded.load(path);
    std::remove(path.c_str());
    require(sections(loaded.document()) == sections(editor.document()), "the formatted section is saved");
}
// However the columns are divided, together they never need more cells than the page has.
void columns_fit_the_page() {
    for (int columns = 1; columns <= 6; ++columns)
        for (int gap = 0; gap <= 1440; gap += 90) {
            Editor editor;
            editor.type(U"text");
            editor.view_width(1);
            SectionPatch change;
            change[1] = columns;
            change[2] = gap;
            editor.format_section(change);
            const int cells = editor.layout().columns_for(0) * columns + (columns - 1) * ((gap + 72) / 144);
            require(cells <= 65 && cells > 65 - columns, "columns fill the page and no more");
        }
}
// Repartition columns without changing the paper, margins, gutter or unrelated flags.
void geometry_and_mixed() {
    SectionProperties original;
    original.column_width = 9001;
    original.header_top = 750;
    original.footer_overlap = true;
    SectionPatch columns;
    columns[1] = 3;
    columns[2] = 361;
    auto expected = original;
    expected.columns = 3; expected.column_spacing = 361; expected.column_width = (9001 - 722) / 3;
    require(section_change(original, columns) == expected, "columns retain unrelated properties");
    require(margin_value(expected, MarginField::Right) - margin_value(original, MarginField::Right) == 2,
        "leftover twips go to right margin");
    Editor editor;
    editor.type(U"first"); editor.enter(); editor.type(U"ending");
    editor.insert_break(BreakKind::NextPage); editor.type(U"last");
    editor.place_cursor({0, 0});
    const auto before = sections(editor.document());
    editor.format_section(patch(SectionField::Columns, 2));
    editor.undo(); require(sections(editor.document()) == before, "distant ending-break Undo");
    editor.redo();
    editor.select_all();
    require(!editor.section_values()[1], "mixed columns empty");
    const auto mixed = sections(editor.document());
    editor.format_section(patch(SectionField::PageStart, 9));
    auto changed = mixed;
    for (auto& properties : changed) properties.first_page_number = 9;
    require(sections(editor.document()) == changed, "only changed fields apply to mixed sections");
    editor.undo(); require(sections(editor.document()) == mixed, "mixed sections one Undo");
    editor.redo(); require(sections(editor.document()) == changed, "mixed sections Redo");
    for (auto invalid : {patch(SectionField::Columns, 0), patch(SectionField::Columns, 17),
                        patch(SectionField::Gap, 65535), patch(SectionField::PageFormat, 5)}) {
        bool rejected = false;
        try { editor.format_section(invalid); } catch (const std::invalid_argument&) { rejected = true; }
        require(rejected && sections(editor.document()) == changed, "invalid section edit atomic");
    }
    original.styled = true;
    bool rejected = false;
    try { section_change(original, columns); } catch (const std::invalid_argument&) { rejected = true; }
    require(rejected, "styled sections refused");
    require(section_number("65534", 65534) == 65534 && !section_number("65535", 65534) &&
        !section_number("1.5", 16) && !section_number("-1", 16), "whole-number parsing");
}
// Section starts change page/column placement immediately, including after Undo and Redo.
void starts_in_both_views() {
    for (int view : {0, 1, 129}) {
        for (int start = 0; start <= 4; ++start) {
            Editor editor;
            editor.type(U"first"); editor.insert_break(BreakKind::NextPage); editor.type(U"second");
            editor.select_all(); editor.format_section(patch(SectionField::Columns, 2));
            editor.place_cursor({1, 0}); editor.view_width(view);
            editor.format_section(patch(SectionField::Start, start));
            const auto page = editor.page_number();
            require(page == static_cast<size_t>(start == 0 || (start == 1 && view) ? 1 : start == 3 ? 3 : 2),
                "section start page in each view");
            compare(editor);
            editor.undo(); compare(editor); editor.redo(); compare(editor);
        }
    }
}
// Geometry history must retain monotonic layout revisions so cached cursor lines cannot become stale.
void cursor_history() {
    for (int view : {0, 129}) {
        Editor editor;
        editor.type(std::u32string(5000, U'a'));
        editor.view_width(view);
        editor.format_section(patch(SectionField::Columns, 4));
        for (size_t repeat = 0; repeat < 10; ++repeat) {
            require(editor.line() == editor.layout().line_of(editor.cursor()), "section cursor after reflow");
            editor.undo();
            require(editor.line() == editor.layout().line_of(editor.cursor()), "section cursor after Undo");
            editor.redo();
            require(editor.line() == editor.layout().line_of(editor.cursor()), "section cursor after Redo");
        }
    }
}
// Private fixtures remain optional; named SEP values survive changing each documented field.
void samples() {
    for (const auto* name : {"NEWS.DOC", "SECT5.DOC"}) {
        auto path = std::filesystem::path(EP_FORMAT_SAMPLES) / name;
        // Samples made for this project lie beside the folder with Word's own.
        if (!std::filesystem::exists(path)) path = std::filesystem::path(EP_FORMAT_SAMPLES).parent_path() / name;
        if (!std::filesystem::exists(path)) {
            std::cout << "SKIPPED: no Section sample " << name << '\n';
            continue;
        }
        Editor editor;
        require(editor.load(path.string()).empty(), "section sample loads");
        editor.select_all();
        editor.format_section({2, 2, 360, 5, 2, 1, 1, 5, 240, 1});
        WordInfo info;
        size_t lost = 0;
        auto loaded = parse_word(format_word(editor.document(), info, lost), info);
        require(!lost && sections(loaded) == sections(editor.document()), "edited sample section properties survive");
    }
}
// Random section ranges, column edits and typing must agree with a full rebuild in both views.
void random_edits() {
    std::mt19937 random(0x5EC710);
    for (int view : {0, 1, 129}) {
        Editor editor;
        for (size_t paragraph = 0; paragraph < 8; ++paragraph) {
            editor.type(std::u32string(30 + random() % 100, U'a'));
            if (paragraph < 7) editor.insert_break(BreakKind::NextPage);
        }
        editor.view_width(view);
        for (size_t operation = 0; operation < 300; ++operation) {
            editor.place_cursor({random() % editor.document().size(), 0});
            if (random() % 2) editor.place_cursor({random() % editor.document().size(), 0}, true);
            switch (random() % 7) {
                case 0: editor.type(U"word"); break;
                case 1: editor.enter(); break;
                case 2: editor.undo(); break;
                case 3: editor.redo(); break;
                default: editor.format_section({static_cast<int>(random() % 5),
                    1 + static_cast<int>(random() % 4), 144 * static_cast<int>(random() % 4), {}, {}, {}, {}, {}, {}, {}});
            }
            compare(editor);
        }
    }
}
} // namespace
// Extend the separate Format runner without adding another main function.
void format_section_tests() {
    every_field(); empty_last_section(); columns_fit_the_page(); geometry_and_mixed(); starts_in_both_views(); cursor_history(); samples(); random_edits();
}
