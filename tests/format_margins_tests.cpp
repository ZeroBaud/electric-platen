// Section margin operations are independent of terminal geometry and private fixtures.
#include "core/editor.hpp"
#include "core/textio.hpp"
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <random>
#include <stdexcept>

namespace {
using namespace ep;
// Report failures through the runner's stdout exception handler, including on DOS.
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
// Supply one field without overwriting mixed values in the other fields.
MarginPatch patch(MarginField field, int value) {
    MarginPatch result;
    result[static_cast<size_t>(field)] = value;
    return result;
}
// Read every section, including the final one, to detect changes outside the target.
std::vector<SectionProperties> sections(const Document& document) {
    std::vector<SectionProperties> result;
    for (size_t paragraph = 0; paragraph < document.size(); ++paragraph)
        for (char32_t character : document[paragraph])
            if (is_section_break(character)) result.push_back(document.section_format(character));
    result.push_back(document.final_section);
    return result;
}
// Check incremental wrapping and printed positions against fresh caches after each operation.
void compare(Editor& editor) {
    Layout rebuilt;
    rebuilt.build(editor.document(), editor.page());
    const auto& cached = editor.layout();
    require(cached.line_count() == rebuilt.line_count(), "margin line count matches rebuild");
    PageView pages;
    for (size_t line = 0; line < cached.line_count(); ++line) {
        const auto& actual = cached.line(line);
        const auto& fresh = rebuilt.line(line);
        require(actual.paragraph == fresh.paragraph && actual.start == fresh.start && actual.length == fresh.length &&
                actual.origin == fresh.origin && actual.page_number == fresh.page_number && actual.page_line == fresh.page_line,
                "margin rows match rebuild");
        if (editor.page().layout_width)
            require(editor.page_view().locate(line, editor.document(), cached) ==
                    pages.locate(line, editor.document(), rebuilt), "margin printed placement matches rebuild");
    }
}
// Every editable field creates one history step and survives actual disk writing and loading.
void fields_and_history() {
    const std::array<int, 8> values = {720, 1080, 720, 2160, 360, 1, 11906, 16838};
    for (size_t field = 0; field < values.size(); ++field) {
        Editor editor;
        editor.type(std::u32string(200, U'a'));
        const auto before = editor.margin_values();
        const auto before_width = editor.layout().columns_for(0);
        editor.format_margins(patch(static_cast<MarginField>(field), values[field]));
        const auto after = editor.margin_values();
        require(after[field] == values[field], "margin field applied");
        for (size_t untouched = 0; untouched < values.size(); ++untouched)
            if (untouched != field) require(after[untouched] == before[untouched], "untouched margins survive");
        require(editor.document().has_final_section && editor.document().has_section_table, "plain document gets page properties");
        editor.undo();
        require(!editor.document().has_final_section && !editor.document().has_section_table && editor.margin_values() == before,
                "Undo removes newly created page properties");
        require(editor.layout().columns_for(0) == before_width, "Undo restores plain wrap width");
        editor.redo();
        require(editor.margin_values() == after, "Redo restores margins");
        const std::string filename = "format-margin-history.doc";
        require(editor.save(filename, Editor::FileFormat::Word).empty(), "margin disk save");
        Editor loaded;
        const auto error = loaded.load(filename);
        std::remove(filename.c_str());
        require(error.empty() && loaded.margin_values() == after, "margin disk reload");
        editor.format_margins({});
        editor.format_margins(patch(static_cast<MarginField>(field), values[field]));
        editor.undo();
        require(!editor.document().has_final_section, "no-op margins create no history");
    }
    // Empty documents also need a real final section record when saved.
    Editor empty;
    empty.format_margins(patch(MarginField::Left, 720));
    WordInfo info;
    size_t lost = 0;
    const auto loaded = parse_word(format_word(empty.document(), info, lost), info);
    require(loaded.has_final_section && loaded.final_section.left_margin == 720, "empty document margins save");
}
// A reversed selection reaches the ending breaks outside its paragraph range and the final section.
void mixed_sections() {
    Editor editor;
    editor.type(U"first"); editor.insert_break(BreakKind::NextPage);
    editor.type(U"middle"); editor.insert_break(BreakKind::SamePage); editor.type(U"last");
    editor.place_cursor({0, 0});
    editor.format_margins(patch(MarginField::Left, 720));
    editor.place_cursor({1, 0});
    editor.format_margins(patch(MarginField::Top, 720));
    const auto before = sections(editor.document());
    editor.place_cursor({2, 1}); editor.place_cursor({0, 1}, true);
    require(!editor.margin_values()[0] && !editor.margin_values()[2], "mixed section fields are blank");
    editor.format_margins(patch(MarginField::Bottom, 720));
    auto expected = before;
    for (auto& properties : expected) properties.text_height = properties.page_height - properties.top_margin - 720;
    require(sections(editor.document()) == expected, "patch preserves each section's other values");
    editor.undo(); require(sections(editor.document()) == before, "all selected sections undo together");
    editor.redo(); require(sections(editor.document()) == expected, "all selected sections redo together");
    // A cursor in the first paragraph must capture its much later ending break in Undo.
    Editor distant;
    distant.type(U"first"); distant.enter(); distant.type(U"second");
    distant.insert_break(BreakKind::NextPage); distant.type(U"third");
    distant.place_cursor({0, 0});
    const auto initial = sections(distant.document());
    distant.format_margins(patch(MarginField::Right, 720));
    distant.undo(); require(sections(distant.document()) == initial, "distant ending break restored");
}
// A wide Layout window scales the page, but wider margins must still make the text narrower.
void scaled_margins() {
    Editor editor;
    editor.type(U"text");
    editor.view_width(140);
    const int before = editor.layout().columns_for(0);
    editor.format_margins(patch(MarginField::Left, 1440));
    editor.format_margins(patch(MarginField::Right, 1441));
    const int usual = editor.layout().columns_for(0);
    editor.format_margins(patch(MarginField::Left, 2880));
    const int narrow = editor.layout().columns_for(0);
    require(before == 140 && usual >= 138 && narrow < usual * 9 / 10 && narrow > usual * 8 / 10,
            "margins show in proportion in a wide window");
}
// Validate atomically; geometry and unrequested section values cannot be silently altered.
void geometry() {
    SectionProperties original;
    original.columns = 3; original.column_spacing = 360; original.column_width = 3000;
    original.line_number_increment = 7; original.page_number_alignment = 3;
    original.header_overlap = true; original.style = 11;
    auto changed = margins_change(original, patch(MarginField::Right, 0));
    auto expected = original;
    expected.column_width = 3240;
    require(changed == expected, "multicolumn margin changes only width");
    // One twip can't be shared by three columns: it goes to the margin instead of being refused.
    expected.column_width = 3239;
    require(margins_change(original, patch(MarginField::Right, 1)) == expected, "columns stay equal");
    for (const auto& invalid : {patch(MarginField::Top, 65535), patch(MarginField::Width, 1),
                              patch(MarginField::Left, -1), patch(MarginField::Mirror, 2)}) {
        bool rejected = false;
        try { margins_change(original, invalid); } catch (const std::invalid_argument&) { rejected = true; }
        require(rejected, "invalid margin combination rejected");
    }
    Editor editor; editor.type(U"body");
    const auto before = editor.margin_values();
    bool rejected = false;
    try { editor.format_margins(patch(MarginField::Bottom, 65535)); }
    catch (const std::invalid_argument&) { rejected = true; }
    require(rejected && editor.margin_values() == before && !editor.document().has_final_section,
            "invalid request leaves document and history unchanged");
    original.styled = true;
    rejected = false;
    try { margins_change(original, patch(MarginField::Top, 720)); }
    catch (const std::invalid_argument&) { rejected = true; }
    require(rejected, "styled section refused");
}
// Random documents mix margins, section ranges, typing, Enter, Undo and Redo in both views.
void random_margins() {
    std::mt19937 random(0x4A4615);
    for (int view : {0, 1, 129}) {
        for (size_t trial = 0; trial < 5; ++trial) {
            Editor editor;
            for (size_t paragraph = 0; paragraph < 5; ++paragraph) {
                editor.type(std::u32string(20 + random() % 150, U'a' + paragraph));
                if (paragraph < 4) {
                    if (random() % 2) editor.insert_break(BreakKind::NextPage);
                    else editor.enter();
                }
            }
            editor.view_width(view);
            for (size_t operation = 0; operation < 90; ++operation) {
                const size_t paragraph = random() % editor.document().size();
                editor.place_cursor({paragraph, random() % (editor.document()[paragraph].size() + 1)});
                if (random() % 3 == 0) editor.place_cursor({random() % editor.document().size(), 0}, true);
                switch (random() % 7) {
                    case 0: editor.type(U" words "); break;
                    case 1: editor.enter(); break;
                    case 2: editor.undo(); break;
                    case 3: editor.redo(); break;
                    default: {
                        const auto field = static_cast<MarginField>(random() % 8);
                        const int value = field == MarginField::Mirror ? random() % 2 :
                            field == MarginField::Width ? 12240 + 144 * (random() % 5) :
                            field == MarginField::Height ? 15840 + 240 * (random() % 5) : 360 + 144 * (random() % 8);
                        editor.format_margins(patch(field, value));
                    }
                }
                compare(editor);
            }
        }
    }
}
// Real SEP records corroborate dimensions; saving edits retains every other decoded property.
void sample_margins() {
    const std::filesystem::path root(EP_FORMAT_SAMPLES);
    for (const auto* name : {"NEWS.DOC", "MARGIN.DOC"}) {
        auto path = root / name;
        // Samples made for this project lie beside the folder with Word's own.
        if (!std::filesystem::exists(path)) path = std::filesystem::path(EP_FORMAT_SAMPLES).parent_path() / name;
        if (!std::filesystem::exists(path)) {
            std::cout << "SKIPPED: no margin sample " << name << '\n';
            continue;
        }
        WordInfo info;
        auto document = parse_word(read_file(path.string()), info);
        require(info.not_understood.empty(), "sample margin properties understood");
        const auto before = sections(document);
        require(before.front().page_width == 12240 && before.front().page_height == 15840,
                "Word samples confirm Letter dimensions");
        require(margin_value(before.front(), MarginField::Right) == (std::string(name) == "NEWS.DOC" ? 1080 : 1800),
                "sample right margin derived from column widths");
        for (size_t paragraph = 0; paragraph < document.size(); ++paragraph)
            for (size_t offset = 0; offset < document[paragraph].size(); ++offset)
                if (is_section_break(document[paragraph][offset])) {
                    const auto original = document.section_format(document[paragraph][offset]);
                    document.replace_section_break({paragraph, offset}, margins_change(original, patch(MarginField::Bottom, 720)));
                }
        if (document.has_final_section)
            document.final_section = margins_change(document.final_section, patch(MarginField::Bottom, 720));
        size_t lost = 0;
        WordInfo loaded_info;
        const auto reloaded = parse_word(format_word(document, info, lost), loaded_info);
        require(!lost && loaded_info.not_understood.empty() && sections(reloaded) == sections(document),
                "edited sample retains all section values after saving");
        for (size_t paragraph = 0; paragraph < document.size(); ++paragraph) {
            const auto original = document.paragraph_data(paragraph);
            const auto loaded = reloaded.paragraph_data(paragraph);
            require(original.char_formats == loaded.char_formats && original.para_format == loaded.para_format &&
                    original.anchors == loaded.anchors, "margin sample saves untouched paragraph and character bytes");
        }
    }
}
} // namespace

// Invoked by format_tests so the existing CTest registration covers this box too.
void format_margins_tests() {
    fields_and_history(); mixed_sections(); geometry(); scaled_margins(); random_margins(); sample_margins();
}
