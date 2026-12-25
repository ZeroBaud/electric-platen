// Tests of style sheets: reading and writing .STY files.
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <random>

#include "core/editor.hpp"
#include "core/textio.hpp"

#include "core/style_sheet.hpp"

using namespace ep;

static int failures = 0;
#define CHECK(condition) do { if (!(condition)) { ++failures; std::cout << "FAIL line " << __LINE__ << ": " #condition "\n"; } } while (false)

static bool same_styles(const StyleSheet& first, const StyleSheet& second) {
    if (first.styles.size() != second.styles.size()) return false;
    for (size_t index = 0; index < first.styles.size(); ++index) {
        const auto& one = first.styles[index];
        const auto& other = second.styles[index];
        if (one.code != other.code || one.key != other.key || one.remark != other.remark ||
            one.characters != other.characters || one.paragraph != other.paragraph) return false;
    }
    return true;
}

static void sheet_survives_saving() {
    StyleSheet sheet;
    sheet.styles.push_back({88, "H1", U"Main heading", FormatBytes("\x00\x21\x1C", 3), FormatBytes("\xB0\x08\x58", 3)});
    sheet.styles.push_back({1, "ST", U"Strong é", FormatBytes("\x00\x41\x14", 3), {}});
    sheet.styles.push_back({30, "", U"", {}, FormatBytes("\x3C\x00\x1E", 3)});
    // Enough styles to need several pages of formatting.
    for (int code = 40; code < 80; ++code)
        sheet.styles.push_back({code, "P" + std::string(1, static_cast<char>('A' + code - 40)), U"Style", FormatBytes(5, static_cast<char>(code)), FormatBytes(20, static_cast<char>(code))});
    const auto bytes = format_style_sheet(sheet);
    CHECK(is_style_sheet(bytes));
    const auto read = parse_style_sheet(bytes);
    CHECK(read.info.not_understood.empty());
    CHECK(same_styles(sheet, read));
    CHECK(format_style_sheet(read) == bytes);
    WordInfo info;
    bool refused = false;
    try { parse_word(bytes, info); } catch (const std::runtime_error&) { refused = true; }
    CHECK(refused); // A style sheet isn't a document.
}

// Word 5.5 hangs on a sheet whose format pages say a style has nothing stored (FFFF).
static void nothing_stored_is_written_as_zero() {
    StyleSheet sheet;
    sheet.styles.push_back({30, "N", U"Plain", {}, {}});
    sheet.styles.push_back({1, "EM", U"Emphasis", FormatBytes("\x00\x02", 2), {}});
    const auto bytes = format_style_sheet(sheet);
    // Text takes one 128-byte page after the header; then a page of letters and one of paragraphs.
    for (const size_t page : {size_t{2}, size_t{3}}) {
        const size_t count = static_cast<unsigned char>(bytes[page * 128 + 127]);
        CHECK(count > 0);
        for (size_t run = 0; run < count; ++run)
            CHECK(bytes.substr(page * 128 + 4 + run * 6 + 4, 2) != "\xFF\xFF");
    }
    CHECK(same_styles(sheet, parse_style_sheet(bytes)));
}

static void finding_styles() {
    StyleSheet sheet;
    sheet.styles.push_back({31, "LE", U"List entry", {}, {}});
    sheet.styles.push_back({32, "", U"No key", {}, {}});
    CHECK(sheet.find(31) == &sheet.styles[0] && !sheet.find(33));
    CHECK(sheet.find_key("le") == &sheet.styles[0] && !sheet.find_key("L") && !sheet.find_key(""));
    Style style;
    style.code = 29;
    CHECK(sheet.styles[0].kind() == StyleKind::Paragraph && style.kind() == StyleKind::Character);
    style.code = 105;
    CHECK(style.kind() == StyleKind::Section);
    CHECK(style_name(38) == "Paragraph 8" && style_name(39) == "Footnote" && style_name(40) == "Paragraph 9" && style_name(52) == "Paragraph 21");
    CHECK(style_name(94) == "Heading 7" && style_name(108) == "Section 3" && style_name(95).empty());
}

static void damaged_sheets() {
    StyleSheet sheet;
    sheet.styles.push_back({31, "LE", U"List entry", FormatBytes("\x00\x41", 2), {}});
    const auto bytes = format_style_sheet(sheet);
    for (size_t length = 0; length < bytes.size(); ++length) {
        try { parse_style_sheet(std::string_view(bytes).substr(0, length)); } catch (const std::runtime_error&) {}
    }
    for (size_t place = 0; place < bytes.size(); ++place) for (const char value : {'\0', '\x7F', '\xFF'}) {
        auto changed = bytes;
        changed[place] = value;
        try { parse_style_sheet(changed); } catch (const std::runtime_error&) {}
    }
    sheet.styles[0].remark = std::u32string(29, U'x');
    bool refused = false;
    try { format_style_sheet(sheet); } catch (const std::runtime_error&) { refused = true; }
    CHECK(refused);
}

// Keep generated fixtures in this copy and remove only this test's own files.
struct StyleFiles {
    std::filesystem::path folder = std::filesystem::current_path() / "build/styletmp";
    // A private fixture folder also exercises mixed-case directory lookup.
    StyleFiles() { std::filesystem::create_directories(folder / "MiXeD"); }
    // Third-party sheets are never copied here.
    // A DOS emulator may keep a file of its own in the folder, so leaving it behind isn't an error.
    ~StyleFiles() { std::error_code ignored; std::filesystem::remove_all(folder, ignored); }
    // Write a generated document with the requested attached name.
    std::string document(const Document& document, const std::string& name) const {
        WordInfo information;
        information.style_sheet_name = name;
        size_t lost = 0;
        const auto path = folder / "styled.doc";
        write_file(path.string(), format_word(document, information, lost));
        CHECK(lost == 0);
        return path.string();
    }
};

// All properties here are our own, using the existing documented format encoders.
static StyleSheet display_sheet() {
    StyleSheet sheet;
    const auto normal = paragraph_change({}, ParagraphField::Left, 720);
    auto heading = paragraph_change({}, ParagraphField::Alignment, 1);
    heading = paragraph_change(heading, ParagraphField::Before, 240);
    sheet.styles.push_back({30, "N", U"Ordinary", character_change({}, CharacterField::Italic, 1), normal});
    sheet.styles.push_back({88, "H1", U"Title", character_change(character_change({}, CharacterField::Bold, 1), CharacterField::Size, 28), heading});
    sheet.styles.push_back({1, "ST", U"Underlined", character_change({}, CharacterField::Underline, 1), {}});
    return sheet;
}

// Real Word's one-byte references, heading suffix and empty character runs are kept literally.
static Document reference_document() {
    ParagraphData heading{U"Title", {}, {}, FormatBytes("\xB1\0\x1E\x01", 4)};
    ParagraphData body{U"Body text", {}, {}, {}};
    body.char_formats.assign(body.text.size(), {});
    body.char_formats[1] = FormatBytes("\x03", 1);
    body.char_formats[2] = character_change({}, CharacterField::Bold, 1);
    ParagraphData missing{U"Unknown", {}, {}, FormatBytes("\xCF", 1)};
    return Document(std::vector<ParagraphData>{heading, body, missing});
}

// Display and measurement never expand references in the document or the saved file.
static void display_without_materializing() {
    auto document = reference_document();
    const auto original = document;
    size_t lost = 0;
    const auto before = format_word(document, {}, lost);
    const auto sheet = std::make_shared<StyleSheet>(display_sheet());
    document.display_styles(sheet);
    CHECK(document.para_format(0) == FormatBytes("\xB1\0\x1E\x01", 4));
    CHECK(document.shown_para_format(0).size() > 3 && document.shown_para_format(0)[3] == 1);
    CHECK(paragraph_value(document.shown_para_format(0), ParagraphField::Alignment) == 1);
    CHECK(paragraph_value(document.shown_para_format(1), ParagraphField::Left) == 720);
    CHECK(character_value(document.shown_char_format(0, 0), CharacterField::Bold) == 1);
    CHECK(character_value(document.shown_mark_format(0), CharacterField::Size) == 28);
    CHECK(character_value(document.shown_char_format(1, 0), CharacterField::Italic) == 1);
    CHECK(character_value(document.shown_char_format(1, 1), CharacterField::Underline) == 1);
    CHECK(character_value(document.shown_char_format(1, 1), CharacterField::Italic) == 0);
    CHECK(character_value(document.shown_char_format(1, 2), CharacterField::Bold) == 1);
    CHECK(character_value(document.shown_char_format(1, 2), CharacterField::Italic) == 0);
    CHECK(document.shown_para_format(2) == original.para_format(2));
    CHECK(format_word(document, {}, lost) == before);
    for (size_t paragraph = 0; paragraph < document.size(); ++paragraph)
        CHECK(document.paragraph_data(paragraph) == original.paragraph_data(paragraph));
    const auto* cached = &document.shown_char_format(0, 0);
    for (size_t repeat = 0; repeat < 2000; ++repeat) CHECK(cached == &document.shown_char_format(0, 1));
    // Interning a new direct format extends the caches without a document-wide style pass.
    document.set_para_format(2, paragraph_change({}, ParagraphField::Right, 144));
    CHECK(paragraph_value(document.shown_para_format(2), ParagraphField::Right) == 144);
    document.insert_formatted({2, 0}, U"!", FormatBytes("\x03", 1));
    CHECK(character_value(document.shown_char_format(2, 0), CharacterField::Underline) == 1);
    // Longer flagged character prefixes are not established style-only references.
    auto with_character_normal = display_sheet();
    with_character_normal.styles.push_back({0, "NC", U"Normal letters", character_change({}, CharacterField::Bold, 1), {}});
    const FormatBytes field("\x01\0\x18\x40", 4);
    Document field_document(std::vector<ParagraphData>{{U"\x02", {field}, {}, {}}});
    field_document.display_styles(std::make_shared<StyleSheet>(with_character_normal));
    CHECK(field_document.shown_char_format(0, 0) == field);
    CHECK(is_field(field_document.shown_char_format(0, 0)));
    document.display_styles({});
    CHECK(&document.shown_para_format(0) == &document.para_format(0));
    CHECK(&document.shown_char_format(0, 0) == &document.char_format(0, 0));
}

// A missing Normal is quiet; missing or unreadable named sheets do not prevent document saving.
static void sheet_lookup_and_warnings() {
    StyleFiles files;
    const auto sheet_bytes = format_style_sheet(display_sheet());
    write_file((files.folder / "MiXeD/Our.StY").string(), sheet_bytes);
    const auto original = reference_document();
    for (const auto& name : {"mixed/OUR.sty", "MiXeD\\Our.StY"}) {
        Editor editor;
        CHECK(editor.load(files.document(original, name)).empty());
        CHECK(editor.style_notice().empty());
        CHECK(editor.document().has_display_styles());
        CHECK(editor.current_display_format() != editor.current_format());
        CHECK(editor.paragraph_values()[static_cast<size_t>(ParagraphField::Alignment)] == 1);
        CHECK(!editor.modified() && !editor.can_undo());
    }
    write_file((files.folder / "Our.StY").string(), sheet_bytes);
    Editor editor;
    editor.load(files.document(original, "C:\\OLD\\OUR.STY"));
    CHECK(editor.document().has_display_styles());
    editor.load(files.document(original, "C:OUR.STY"));
    CHECK(editor.document().has_display_styles());
    const auto filename = editor.filename();
    const auto stored = read_file(filename);
    editor.save(filename, Editor::FileFormat::Word);
    CHECK(read_file(filename) == stored);
    editor.type(U'!');
    CHECK(editor.document().char_format(0, 0).empty()); // Typing keeps paragraph inheritance.
    editor.enter();
    CHECK(editor.document().para_format(1) == original.para_format(0));
    CHECK(editor.document().mark_format(1).empty());
    editor.load(files.document(original, "MISSING.STY"));
    CHECK(editor.style_notice() == "Missing style sheet: MISSING.STY");
    CHECK(!editor.word_save_blocked() && !editor.document().has_display_styles());
    editor.load(files.document(original, "C:\\OLD\\normal.sty"));
    CHECK(editor.style_notice().empty());
    editor.load(files.document(original, "C:NORMAL.STY"));
    CHECK(editor.style_notice().empty());
    write_file((files.folder / "bad.sty").string(), "broken");
    editor.load(files.document(original, "bad.sty"));
    CHECK(editor.style_notice().find("bad.sty") != std::string::npos);
    CHECK(!editor.word_save_blocked() && !editor.document().has_display_styles());
    editor.clear();
    CHECK(editor.style_notice().empty());
    // A sheet lacking Normal never supplies implicit formatting.
    auto no_normal = display_sheet();
    no_normal.styles.erase(no_normal.styles.begin());
    auto document = original;
    document.display_styles(std::make_shared<StyleSheet>(no_normal));
    CHECK(document.shown_para_format(1).empty());
    CHECK(document.shown_char_format(1, 0).empty());
}

// A full independent layout of resolved copies checks both wrapping and printed placement.
static void same_as_full_layout(const Editor& editor) {
    const auto& source = editor.document();
    std::vector<ParagraphData> paragraphs;
    for (size_t paragraph = 0; paragraph < source.size(); ++paragraph) {
        auto data = source.paragraph_data(paragraph);
        data.para_format = source.shown_para_format(paragraph);
        data.mark_format = source.shown_mark_format(paragraph);
        data.char_formats.clear();
        for (size_t offset = 0; offset < data.text.size(); ++offset)
            data.char_formats.push_back(source.shown_char_format(paragraph, offset));
        paragraphs.push_back(std::move(data));
    }
    Document resolved(paragraphs);
    Layout full;
    full.build(resolved, editor.page());
    CHECK(full.line_count() == editor.layout().line_count());
    PageView pages;
    for (size_t line = 0; line < std::min(full.line_count(), editor.layout().line_count()); ++line) {
        const auto& expected = full.line(line);
        const auto& actual = editor.layout().line(line);
        CHECK(expected.start == actual.start && expected.length == actual.length && expected.origin == actual.origin);
        CHECK(expected.paragraph == actual.paragraph && expected.columns == actual.columns);
        CHECK(expected.page_number == actual.page_number && expected.page_line == actual.page_line);
        if (editor.page().layout_width) {
            const auto fresh = pages.locate(line, resolved, full);
            const auto reused = editor.page_view().locate(line, source, editor.layout());
            CHECK(fresh.page == reused.page && fresh.row == reused.row && fresh.left == reused.left && fresh.width == reused.width);
        }
    }
}

// Direct changes freeze resolved properties, keep style identity, and undo in one step.
static void direct_changes_and_incremental_layout() {
    StyleFiles files;
    write_file((files.folder / "own.sty").string(), format_style_sheet(display_sheet()));
    const auto original = reference_document();
    for (int width : {0, 76}) {
        Editor editor;
        editor.load(files.document(original, "own.sty"));
        editor.view_width(width);
        same_as_full_layout(editor);
        ParagraphPatch patch;
        patch[static_cast<size_t>(ParagraphField::Alignment)] = 2;
        editor.format_paragraph(patch);
        const auto changed = editor.document().para_format(0);
        CHECK(changed.size() == 108 && static_cast<unsigned char>(changed[0]) == 176 && static_cast<unsigned char>(changed[2]) == 88);
        CHECK(paragraph_value(changed, ParagraphField::Before) == 240);
        CHECK(changed[3] == 1); // Direct changes keep the heading level Word stored beside the reference.
        editor.undo();
        CHECK(editor.document().para_format(0) == original.para_format(0) && !editor.modified());
        editor.redo();
        CHECK(editor.document().para_format(0) == changed);
        editor.undo();
        editor.place_cursor({1, 1});
        editor.place_cursor({1, 2}, true);
        editor.format_character(CharacterField::Bold, 1);
        const auto letters = editor.document().char_format(1, 1);
        CHECK(letters.size() == 6 && static_cast<unsigned char>(letters[0]) == 2);
        CHECK(character_value(letters, CharacterField::Bold) && character_value(letters, CharacterField::Underline));
        editor.undo();
        CHECK(editor.document().char_format(1, 1) == FormatBytes("\x03", 1));
        editor.redo();
        CHECK(editor.document().char_format(1, 1) == letters);
        editor.place_cursor({0, 1});
        editor.format_character(CharacterField::Italic, 1);
        editor.type(U'!');
        CHECK(character_value(editor.document().char_format(0, 1), CharacterField::Bold));
        CHECK(character_value(editor.document().char_format(0, 1), CharacterField::Italic));
        // Random local edits exercise the same shortcuts as ordinary documents.
        std::mt19937 random(8255);
        for (size_t trial = 0; trial < 100; ++trial) {
            const size_t paragraph = random() % editor.document().size();
            editor.place_cursor({paragraph, random() % (editor.document()[paragraph].size() + 1)});
            switch (random() % 5) {
                case 0: editor.type(U"more "); break;
                case 1: editor.enter(); break;
                case 2: editor.backspace(); break;
                case 3: editor.undo(); break;
                default: editor.redo(); break;
            }
            same_as_full_layout(editor);
        }
    }
}

// Section references use the existing documented decoder; no claim of a Word rendering check.
static void section_display_and_sheet_replacement() {
    auto sheet = display_sheet();
    FormatBytes section(18, '\0');
    section[0] = static_cast<char>(210);
    section[2] = static_cast<char>(0xE0); section[3] = 0x3D; // Letter height 15840.
    section[4] = static_cast<char>(0xD0); section[5] = 0x2F; // Letter width 12240.
    section[8] = static_cast<char>(0xA0); section[9] = 0x05; // Top 1440.
    section[10] = static_cast<char>(0xA0); section[11] = 0x05; // Text height 1440.
    section[12] = static_cast<char>(0xA0); section[13] = 0x05; // Left 1440.
    section[14] = static_cast<char>(0x40); section[15] = 0x0B; // Width 2880.
    section[17] = 2;
    sheet.styles.push_back({105, "S", U"Two columns", {}, section});
    auto document = reference_document();
    document.has_final_section = true;
    document.final_section.styled = true;
    document.final_section.style = 105;
    const auto marker = document.import_section(document.final_section);
    document.insert_formatted({2, 0}, std::u32string(1, marker), {});
    size_t lost = 0;
    const auto original = format_word(document, {}, lost);
    document.display_styles(std::make_shared<StyleSheet>(sheet));
    CHECK(document.shown_section_format(marker).columns == 2);
    CHECK(document.shown_final_section().column_width == 2880);
    CHECK(document.final_section.styled && document.final_section.columns == 1);
    Layout layout;
    PageSetup page;
    layout.build(document, page);
    CHECK(layout.columns_for(0) == 20);
    CHECK(format_word(document, {}, lost) == original);
    sheet.styles[1].paragraph = paragraph_change(sheet.styles[1].paragraph, ParagraphField::Alignment, 2);
    document.display_styles(std::make_shared<StyleSheet>(sheet));
    layout.build(document, page);
    CHECK(paragraph_value(document.shown_para_format(0), ParagraphField::Alignment) == 2);
    document.display_styles({});
    layout.build(document, page);
    CHECK(document.shown_final_section() == document.final_section);
}

// Frame discovery may skip several continuous bands before it needs a height-cache entry.
static void skipped_section_bands() {
    for (bool styled : {false, true}) {
        std::vector<ParagraphData> paragraphs(4);
        paragraphs[0].text = U"First band";
        paragraphs[1].text = U"Second band";
        paragraphs[2].text = U"Frame";
        paragraphs[2].para_format = position_change({}, {-80, 0, 0, 0, 1440, 0});
        paragraphs[3].text = U"Body beside the frame";
        Document document(paragraphs);
        document.has_section_table = document.has_final_section = true;
        document.final_section.column_width = 2880;
        document.final_section.text_height = 2400;
        const auto marker = document.import_section(document.final_section);
        document.insert({0, document[0].size()}, std::u32string(1, marker));
        document.insert({1, document[1].size()}, std::u32string(1, marker));
        if (styled) document.display_styles(std::make_shared<StyleSheet>(display_sheet()));
        Layout layout;
        layout.build(document, PageSetup{.layout_width = 1});
        PageView pages;
        const auto page = pages.at_row(0, document, layout);
        CHECK(page.band_heights.size() >= 3);
        CHECK(!page.lines.empty());
        CHECK(pages.locate(Position{2, 0}, document, layout).text(layout).paragraph == 2);
    }
}

// The shipped pair is generated from our own records and opens through the normal editor path.
static void own_demo() {
    // The build's own path means nothing on another computer, such as a DOS one: look beside the program too.
    std::string path = std::string(EP_STYLE_DEMOS) + "/STYLES.DOC";
    if (!std::filesystem::exists(path)) path = "demos/STYLES.DOC";
    if (!std::filesystem::exists(path)) { std::cout << "SKIPPED: the styled demo is not here\n"; return; }
    Editor editor;
    CHECK(editor.load(path).empty() && editor.style_notice().empty());
    CHECK(editor.document().has_display_styles());
    CHECK(editor.document().para_format(0) == FormatBytes("\xB1", 1));
    CHECK(character_value(editor.current_display_format(), CharacterField::Bold) == 1);
    CHECK(editor.paragraph_values()[static_cast<size_t>(ParagraphField::Alignment)] == 1);
    size_t lost = 0;
    WordInfo information;
    const auto bytes = read_file(path);
    parse_word(bytes, information);
    CHECK(format_word(editor.document(), information, lost) == bytes && !lost);
    same_as_full_layout(editor);
}

// Once populated, style caches do not defeat stable-page reuse or add fragment wrapping.
static void styled_page_reuse() {
    std::vector<ParagraphData> paragraphs(180, {U"Ordinary text that fits on one line.", {}, {}, {}});
    auto document = Document(paragraphs);
    auto sheet = display_sheet();
    sheet.styles[0].paragraph = {};
    document.display_styles(std::make_shared<StyleSheet>(sheet));
    Layout layout;
    PageSetup setup{.layout_width = 76};
    layout.build(document, setup);
    PageView pages;
    (void)pages.locate(Position{100, 0}, document, layout);
    document.insert({2, 3}, U"q");
    layout.build(document, setup);
    CHECK(layout.same_page_shape());
    layout_work() = {};
    (void)pages.locate(Position{2, 4}, document, layout);
    CHECK(layout_work().placed_lines == 0 && layout_work().wrapped_fragments == 0);
}

// Word's own sheets are not in the repository; name their folder to check them too.
static void sheets_in(const char* folder) {
    int count = 0;
    for (const auto& entry : std::filesystem::directory_iterator(folder)) {
        if (entry.path().extension() != ".STY") continue;
        std::ifstream file(entry.path(), std::ios::binary);
        const std::string bytes{std::istreambuf_iterator<char>(file), {}};
        const auto sheet = parse_style_sheet(bytes);
        CHECK(sheet.info.not_understood.empty());
        CHECK(same_styles(sheet, parse_style_sheet(format_style_sheet(sheet))));
        ++count;
    }
    // The maintainer's Word-made documents are read in place, never copied into the project.
    const auto sample_path = std::filesystem::path(folder) / "SAMPLE.STY";
    if (std::filesystem::exists(sample_path)) {
        const auto sheet = std::make_shared<StyleSheet>(parse_style_sheet(read_file(sample_path.string())));
        for (const auto* name : {"sa.DOC", "sb.DOC", "sc.DOC"}) {
            const auto path = std::filesystem::path(folder) / "word" / name;
            if (!std::filesystem::exists(path)) continue;
            WordInfo information;
            auto document = parse_word(read_file(path.string()), information);
            size_t lost = 0;
            const auto saved = format_word(document, information, lost);
            document.display_styles(sheet);
            CHECK(format_word(document, information, lost) == saved);
            if (std::string(name) == "sa.DOC") {
                CHECK(paragraph_value(document.shown_para_format(0), ParagraphField::Alignment) == 1);
                CHECK(character_value(document.shown_char_format(0, 0), CharacterField::Size) ==
                    character_value(sheet->find(88)->characters, CharacterField::Size));
            } else if (std::string(name) == "sb.DOC") {
                CHECK(document.para_format(0) == FormatBytes("\x49", 1));
                CHECK(!sheet->find(36)); // This named sheet does not define the applied Paragraph 6.
                CHECK(document.shown_para_format(0) == document.para_format(0));
            } else {
                CHECK(document.char_format(0, 0) == FormatBytes("\x03", 1));
                CHECK(!sheet->find(1)); // The recorded Character 1 lives in a separately saved sheet.
                CHECK(document.shown_char_format(0, 0) == document.char_format(0, 0));
            }
        }
    }
    std::cout << count << " style sheets read and written back\n";
}

void style_attachment_tests(); // In style_attachment_tests.cpp.
void style_application_tests(); // In style_application_tests.cpp.
void style_recording_tests(); // In style_recording_tests.cpp.
void style_defining_tests(); // In style_defining_tests.cpp.

int main(int count, char** arguments) try {
    style_attachment_tests();
    style_application_tests();
    style_recording_tests();
    style_defining_tests();
    sheet_survives_saving();
    nothing_stored_is_written_as_zero();
    finding_styles();
    damaged_sheets();
    display_without_materializing();
    sheet_lookup_and_warnings();
    direct_changes_and_incremental_layout();
    section_display_and_sheet_replacement();
    own_demo();
    styled_page_reuse();
    skipped_section_bands();
    if (count > 1) sheets_in(arguments[1]);
    std::cout << (failures ? "style tests FAILED\n" : "Style tests passed\n");
    return failures != 0;
} catch (const std::exception& error) {
    std::cout << "style tests FAILED: " << error.what() << "\n";
    return 1;
}
