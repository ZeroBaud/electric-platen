#include "core/file_browser.hpp"
#include "ui/file_places.hpp"
#include "ui/dialog_keys.hpp"
// Tests for the editing core. A small self-contained runner: no test library
// needs installing. Run: build/ep_tests (or ctest in the build folder).
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <random>
#include <string>
#include <vector>

#include "core/codepage.hpp"
#include "core/document.hpp"
#include "core/editor.hpp"
#include "core/formatting.hpp"
#include "core/layout.hpp"
#include "core/printer.hpp"
#include "core/settings.hpp"
#include "core/splash.hpp"
#include "ui/view.hpp"
#include "core/textio.hpp"
#include "core/worddoc.hpp"
#include "core/utf8.hpp"

using namespace ep;

namespace {

struct Test {
    const char* name;
    std::function<void()> body;
};
std::vector<Test>& registry() {
    static std::vector<Test> tests;
    return tests;
}
struct Register {
    Register(const char* name, std::function<void()> body) { registry().push_back({name, std::move(body)}); }
};
int failures = 0;
bool skipped = false;   // set by a test that can't run here

// Tests that repeat something thousands of times do less of it on a real or emulated 386.
#if defined(__DJGPP__)
constexpr bool kSlowComputer = true;
#else
constexpr bool kSlowComputer = false;
#endif

#define TEST(name)                                     \
    static void name();                                \
    static Register reg_##name(#name, name);           \
    static void name()

#define CHECK(cond)                                                                \
    do {                                                                           \
        if (!(cond)) {                                                             \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);         \
            ++failures;                                                            \
        }                                                                          \
    } while (0)

std::u32string U(const char* utf8_text) { return from_utf8(utf8_text); }

std::vector<std::u32string> texts(const std::u32string& text, size_t width) {
    std::vector<std::u32string> lines;
    for (const auto& line : wrap(text, 0, width)) lines.push_back(text.substr(line.start, line.length));
    return lines;
}

}  // namespace

// --- UTF-8 -----------------------------------------------------------------

TEST(utf8_round_trip) {
    std::string utf8_text = "caf\xC3\xA9 \xE2\x80\x94 \xF0\x9F\x99\x82 64\xC2\xB0" "F";
    CHECK(to_utf8(from_utf8(utf8_text)) == utf8_text);
    CHECK(from_utf8(utf8_text).size() == 13);
}

TEST(utf8_stray_bytes_kept_as_latin1) {
    std::u32string text = from_utf8("a\xE9" "b");  // Latin-1 e-acute, not valid UTF-8
    CHECK(text.size() == 3);
    CHECK(text[1] == 0xE9);
}

// --- Word wrap ---------------------------------------------------------------

TEST(wrap_breaks_after_last_space_that_fits) {
    auto lines = texts(U("the quick brown fox"), 10);
    CHECK(lines.size() == 2);
    CHECK(lines[0] == U("the quick "));
    CHECK(lines[1] == U("brown fox"));
}

TEST(wrap_lets_spaces_hang_past_the_edge) {
    auto lines = texts(U("abcde     fgh"), 5);
    CHECK(lines.size() == 2);
    CHECK(lines[0] == U("abcde     "));
    CHECK(lines[1] == U("fgh"));
}

TEST(wrap_splits_a_word_longer_than_the_line) {
    auto lines = texts(U("abcdefghij"), 4);
    CHECK(lines.size() == 3);
    CHECK(lines[0] == U("abcd"));
    CHECK(lines[2] == U("ij"));
}

TEST(wrap_empty_paragraph_is_one_line) {
    auto lines = wrap(U(""), 3, 10);
    CHECK(lines.size() == 1);
    CHECK(lines[0].length == 0 && lines[0].last && lines[0].paragraph == 3);
}

TEST(wrap_exact_fit_is_one_line) {
    CHECK(texts(U("abcde"), 5).size() == 1);
}

// --- Layout and pages -------------------------------------------------------

TEST(page_setup_default_is_54_lines_of_65) {
    PageSetup page;
    CHECK(page.body_lines() == 54);
    CHECK(page.columns == 65);
}

TEST(pages_break_every_body_lines) {
    std::vector<std::u32string> paragraphs(120, U("x"));
    Document document(paragraphs);
    Layout layout;
    PageSetup page;
    layout.build(document, page);
    CHECK(layout.pages() == 3);
    CHECK(layout.page_of(53) == 1);
    CHECK(layout.page_of(54) == 2);
    CHECK(layout.line_on_page(54) == 1);
}

TEST(position_on_wrap_boundary_belongs_to_next_line) {
    Document document({U("the quick brown fox")});
    Layout layout;
    PageSetup page;
    page.columns = 10;
    layout.build(document, page);
    CHECK(layout.line_of({0, 9}) == 0);
    CHECK(layout.line_of({0, 10}) == 1);   // start of "brown"
    CHECK(layout.line_of({0, 19}) == 1);   // paragraph end stays on the last line
    CHECK(layout.column_of({0, 12}) == 2);
}

// --- Editing ----------------------------------------------------------------

TEST(typing_enter_and_backspace) {
    Editor editor;
    editor.type(U("hello"));
    editor.enter();
    editor.type(U("world"));
    CHECK(editor.document().size() == 2);
    CHECK(editor.modified());
    editor.doc_start();
    editor.down();
    editor.line_start();
    editor.backspace();  // joins the paragraphs
    CHECK(editor.document().size() == 1);
    CHECK(editor.document()[0] == U("helloworld"));
    CHECK(editor.cursor() == (Position{0, 5}));
}

TEST(delete_at_paragraph_end_pulls_next_up) {
    Editor editor;
    editor.type(U("ab"));
    editor.enter();
    editor.type(U("cd"));
    editor.doc_start();
    editor.line_end();
    editor.delete_char();
    CHECK(editor.document().size() == 1);
    CHECK(editor.document()[0] == U("abcd"));
}

TEST(backspace_at_document_start_does_nothing) {
    Editor editor;
    editor.backspace();
    CHECK(!editor.modified());
    CHECK(editor.document().size() == 1);
}

TEST(up_and_down_keep_the_column) {
    Editor editor;
    editor.type(U("abcdefgh"));
    editor.enter();
    editor.type(U("ab"));
    editor.enter();
    editor.type(U("abcdefgh"));
    editor.doc_start();
    for (int step = 0; step < 6; ++step) editor.right();
    editor.down();
    CHECK(editor.cursor() == (Position{1, 2}));  // short line: clamped
    editor.down();
    CHECK(editor.cursor() == (Position{2, 6}));  // column 6 comes back
}

TEST(left_and_right_cross_paragraphs) {
    Editor editor;
    editor.type(U("ab"));
    editor.enter();
    editor.type(U("cd"));
    editor.doc_start();
    editor.line_end();
    editor.right();
    CHECK(editor.cursor() == (Position{1, 0}));
    editor.left();
    CHECK(editor.cursor() == (Position{0, 2}));
}

TEST(line_end_on_wrapped_line_stays_on_it) {
    Editor editor;
    std::u32string word = U("word ");
    for (int repeat = 0; repeat < 20; ++repeat) editor.type(word);  // 100 characters, wraps at 65
    editor.doc_start();
    editor.line_end();
    CHECK(editor.line() == 0);
    CHECK(editor.column() == 65);
}

TEST(status_numbers_are_one_based) {
    Editor editor;
    CHECK(editor.page_number() == 1);
    CHECK(editor.line_on_page() == 1);
    CHECK(editor.column() == 1);
}

// --- Plain text files -------------------------------------------------------

TEST(text_lines_become_paragraphs) {
    Document document = parse_text("one\r\ntwo\n\nfour\n");
    CHECK(document.size() == 4);
    CHECK(document[0] == U("one"));
    CHECK(document[2].empty());
    CHECK(format_text(document) == "one\ntwo\n\nfour\n");
}

TEST(text_tabs_and_form_feeds) {
    Document document = parse_text("a\tb\fc");
    CHECK(document[0] == U("a   bc"));
}

TEST(text_file_save_and_load) {
    auto path = std::filesystem::temp_directory_path() / "ep-test.txt";
    Editor editor;
    editor.type(U("Dear neighbor,"));
    editor.enter();
    editor.type(U("caf\xC3\xA9"));
    editor.save(path.string(), Editor::file_format_for(path.string()),
                [](const std::string&) { return true; });
    CHECK(!editor.modified());
    Editor reopened;
    reopened.load(path.string());
    CHECK(reopened.document().size() == 2);
    CHECK(reopened.document()[1] == U("caf\xC3\xA9"));
    CHECK(!std::filesystem::exists(path.string() + ".ep-saving"));
    std::filesystem::remove(path);
}

TEST(load_missing_file_throws_and_keeps_document) {
    Editor editor;
    editor.type(U("keep me"));
    bool threw = false;
    try {
        editor.load("/nonexistent/ep/file.txt");
    } catch (const std::exception&) {
        threw = true;
    }
    CHECK(threw);
    CHECK(editor.document()[0] == U("keep me"));
}

// --- DOS text and Word for DOS files ---------------------------------------

namespace {

const char* kWordSamples[] = {"CHARTEST", "LETTER", "MEMO", "NEWS", "OCTOBER", "REPORT", "TYPOS", "WINNERS"};
const char* kTextSamples[] = {"MACROCNV", "OS2_NOTE", "PRINTERS", "WORD_DCA", "WORD_RTF"};

// Microsoft's samples aren't in the repository (they are Microsoft's); see
// tests/samples/word55/README.md. Tests that need them skip when absent.
std::string samples_dir() {
    const char* env = std::getenv("EP_SAMPLES");
    return env && *env ? env : EP_SAMPLES;
}
std::string sample(const std::string& name) { return read_file(samples_dir() + "/" + name + ".DOC"); }
bool have_samples() {
    for (auto sample_name : kWordSamples)
        if (!std::filesystem::exists(samples_dir() + "/" + sample_name + ".DOC")) return false;
    for (auto sample_name : kTextSamples)
        if (!std::filesystem::exists(samples_dir() + "/" + sample_name + ".DOC")) return false;
    return true;
}
#define NEEDS_SAMPLES          \
    if (!have_samples()) {     \
        skipped = true;        \
        return;                \
    }

// Where a Word file says its text ends (header field "fcMac").
uint32_t text_end_of(const std::string& bytes) {
    return static_cast<unsigned char>(bytes[14]) | static_cast<unsigned char>(bytes[15]) << 8 |
           static_cast<unsigned char>(bytes[16]) << 16 | static_cast<uint32_t>(static_cast<unsigned char>(bytes[17])) << 24;
}

bool same(const Document& first, const Document& second) {
    if (first.size() != second.size()) return false;
    for (size_t paragraph = 0; paragraph < first.size(); ++paragraph) {
        if (first[paragraph] != second[paragraph] || first.para_format(paragraph) != second.para_format(paragraph) || first.mark_format(paragraph) != second.mark_format(paragraph)) return false;
        for (size_t char_index = 0; char_index < first[paragraph].size(); ++char_index)
            if (first.char_format(paragraph, char_index) != second.char_format(paragraph, char_index)) return false;
    }
    return true;
}

}  // namespace

namespace {

// Write a small little-endian field in a generated Word fixture.
void section_test_field(std::string& bytes, size_t offset, uint32_t value, size_t width = 2) {
    for (size_t byte = 0; byte < width; ++byte)
        bytes[offset + byte] = static_cast<char>((value >> (8 * byte)) & 0xFF);
}

// Add four section records to our own writer's output, with NEWS's column
// sequence but no Microsoft text or formatting. Each section ends in a FF.
std::string section_test_file() {
    WordInfo info;
    size_t lost_count = 0;
    std::vector<ParagraphData> paragraphs(5);
    const std::u32string text = U"abcd";
    for (size_t paragraph = 0; paragraph < 4; ++paragraph) {
        paragraphs[paragraph].text = std::u32string(1, text[paragraph]) + U"\f";
        // Non-default CHP and PAP make metadata-damage tests detect accidental
        // loss of text formatting as well as accidental loss of text.
        paragraphs[paragraph].char_formats.assign(2, character_change({}, CharacterField::Bold, 1));
        paragraphs[paragraph].para_format = FormatBytes(1, static_cast<char>(paragraph + 1));
    }
    std::string bytes = format_word(Document(std::move(paragraphs)), info, lost_count);
    const size_t format_start = bytes.size();
    // SEP and SETB each occupy one 128-byte file page.
    const size_t table_start = format_start + 128;
    bytes.resize(table_start + 128, '\0');
    section_test_field(bytes, 22, format_start / 128);  // pnSep: section properties
    section_test_field(bytes, 24, table_start / 128);   // pnSetb: section table
    section_test_field(bytes, 26, bytes.size() / 128);  // pnPgtb: no page table
    section_test_field(bytes, 28, bytes.size() / 128);  // pnSumd: no summary
    section_test_field(bytes, 0x6A, bytes.size() / 128); // pnMac: file pages
    section_test_field(bytes, table_start, 5);         // csed: four sections and a dummy
    section_test_field(bytes, table_start + 2, 5);     // csedMax: same in the samples
    const int columns[] = {1, 4, 1, 2};
    for (size_t section = 0; section < 4; ++section) {
        // SEP byte 0 is cch, excluding itself; byte 18 is the column count.
        // Eighteen property bytes plus their length byte occupy 19 bytes.
        const size_t format_at = format_start + section * 19;
        bytes[format_at] = 18;
        bytes[format_at + 18] = static_cast<char>(columns[section]);
        // SETB's four-byte header precedes ten-byte SEDs. cp is text-relative;
        // fcSep at SED byte 6 is an absolute file offset.
        const size_t entry_at = table_start + 4 + section * 10;
        section_test_field(bytes, entry_at, (section + 1) * 2, 4);
        section_test_field(bytes, entry_at + 6, format_at, 4);
    }
    // The dummy SED follows the implicit final paragraph mark (cp = text length + 1).
    const size_t closing_entry = table_start + 4 + 4 * 10; // SETB header plus four real SEDs
    section_test_field(bytes, closing_entry, 9, 4);
    section_test_field(bytes, closing_entry + 6, 0xFFFFFFFF, 4); // fcSep sentinel
    return bytes;
}

// Return section-break positions in document order, for numbering and sample checks.
std::vector<Position> section_positions(const Document& document) {
    std::vector<Position> positions;
    for (size_t paragraph = 0; paragraph < document.size(); ++paragraph)
        for (size_t offset = 0; offset < document[paragraph].size(); ++offset)
            if (is_section_break(document[paragraph][offset])) positions.push_back({paragraph, offset});
    return positions;
}

}  // namespace

// Both kinds of explicit break occupy their own line at every paragraph position.
TEST(wrap_isolates_page_and_section_breaks) {
    for (char32_t character : {kPageBreak, kFirstSectionBreak}) {
        const std::u32string rule(1, character);
        for (size_t width : {size_t(1), size_t(3), size_t(65)}) {
            CHECK(texts(rule + U"abc", width).front() == rule);
            CHECK(texts(U"abc" + rule, width).back() == rule);
            const auto middle = wrap(U"abc" + rule + U"def", 7, width);
            size_t rule_count = 0;
            for (const Line& line : middle) {
                CHECK(line.paragraph == 7);
                if (line.start == 3) {
                    ++rule_count;
                    CHECK(line.length == 1 && !line.last);
                }
            }
            CHECK(rule_count == 1);
            const auto ending = wrap(U"abc" + rule, 0, width);
            CHECK(ending.back().start == 3 && ending.back().length == 1 && ending.back().last);
            CHECK(texts(rule + rule, width) == (std::vector<std::u32string>{rule, rule}));
        }
    }
}

// End may reach the following rule, while vertical motion must still visit each line.
TEST(movement_and_deletion_around_breaks) {
    for (char32_t character : {kPageBreak, kFirstSectionBreak}) {
        Editor editor;
        editor.type(U"abc" + std::u32string(1, character) + U"def");
        editor.doc_start();
        editor.line_end();
        CHECK(editor.cursor() == (Position{0, 3}));
        editor.line_start();
        CHECK(editor.cursor() == (Position{0, 3}));
        editor.up();
        CHECK(editor.cursor() == (Position{0, 0}));
        editor.down();
        CHECK(editor.cursor() == (Position{0, 3}));
        editor.down();
        CHECK(editor.cursor() == (Position{0, 4}));
        editor.up();
        editor.delete_char();
        CHECK(editor.document()[0] == U"abcdef");
        editor.type(character);
        editor.backspace();
        CHECK(editor.document()[0] == U"abcdef");
        editor.doc_start();
        editor.type(character);
        editor.doc_start();
        editor.down();
        CHECK(editor.cursor() == (Position{0, 1}));
        editor.backspace();
        CHECK(editor.document()[0] == U"abcdef");
        editor.doc_end();
        editor.type(character);
        editor.line_start();
        CHECK(editor.cursor() == (Position{0, 6}));
        editor.line_end();
        CHECK(editor.cursor() == (Position{0, 7}));
        editor.backspace();
        CHECK(editor.document()[0] == U"abcdef");
    }
}

// End keeps its ordinary wrap behavior until it reaches the final text before a rule.
TEST(wrapped_text_before_a_break_and_break_selection) {
    Editor editor;
    editor.type(std::u32string(70, U'a') + U"\fafter");
    editor.doc_start();
    editor.line_end();
    CHECK(editor.cursor() == (Position{0, 64}));
    editor.down();
    CHECK(editor.cursor() == (Position{0, 69}));
    editor.line_end();
    CHECK(editor.cursor() == (Position{0, 70}));
    editor.select(true);
    editor.right();
    CHECK(editor.selected({0, 70}));
    CHECK(!editor.selected({0, 69}));
    CHECK(!editor.selected({0, 71}));
    editor.backspace();
    CHECK(editor.document()[0] == std::u32string(70, U'a') + U"after");
    editor.up();
    CHECK(editor.line() == 0);
}

// A raw form feed without a matching SED stays a user page break.
TEST(user_page_break_is_not_a_section) {
    WordInfo info;
    size_t lost_count = 0;
    const Document document = parse_word(format_word(Document({U"before\fafter"}), info, lost_count), info);
    CHECK(document[0] == U"before\f");
    CHECK(document[1] == U"after");
    CHECK(section_positions(document).empty());
    CHECK(lost_count == 0);
}

// Imported properties belong to the ending break; section numbers follow current text order.
TEST(section_numbers_and_columns_survive_edits) {
    WordInfo info;
    Document document = parse_word(section_test_file(), info);
    auto positions = section_positions(document);
    // The fourth section ends the file, so its closing break is kept beside the text.
    CHECK(positions.size() == 3);
    if (positions.size() != 3) return;
    CHECK(document.has_final_section && document.final_section.columns == 2);
    const int following_columns[] = {4, 1, 2};
    for (size_t section = 0; section < positions.size(); ++section) {
        const SectionStart following = document.section_after(positions[section]);
        CHECK(following.number == section + 2);
        CHECK(following.columns == following_columns[section]);
        CHECK(!following.is_empty);
    }
    document.erase_at(positions[0]);
    positions = section_positions(document);
    CHECK(document.section_after(positions[0]).number == 2);
    CHECK(document.section_after(positions[0]).columns == 1);
    document.split({1, 1});  // Move a break to a new paragraph without changing its identity.
    positions = section_positions(document);
    CHECK(document.section_after(positions[0]).number == 2);
    CHECK(document.section_after(positions[1]).columns == 2);
    document.erase_before({2, 0});  // Join the split paragraph again.
    positions = section_positions(document);
    CHECK(positions.front() == (Position{1, 1}));
    CHECK(document.section_after(positions.back()).number == 3);
    // Only a section without any text gets the ending label.
    document.erase_at({3, 0});
    CHECK(document.section_after(positions.back()).is_empty);
    document.insert({3, 0}, U"tail");
    CHECK(!document.section_after(positions.back()).is_empty);
}

// Both file writers retain form feeds without counting section markers as lost characters.
TEST(section_breaks_save_as_form_feeds) {
    WordInfo info;
    const Document document = parse_word(section_test_file(), info);
    CHECK(format_text(document) == "a\f\nb\f\nc\f\nd\n");
    size_t lost_count = 99;
    const std::string saved = format_word(document, info, lost_count);
    CHECK(lost_count == 0);
    CHECK(saved.substr(128, text_end_of(saved) - 128) == "a\fb\fc\fd\f");
    CHECK(section_positions(parse_word(saved, info)).size() == 3);
}

// Word 5.5 forgets the settings of a last section that has no break at its end, so saving always
// writes one, with an empty paragraph between it and the notes.
TEST(last_section_is_closed_as_word_does) {
    const auto text_of = [](const std::string& saved) { return saved.substr(128, text_end_of(saved) - 128); };
    SectionProperties two_columns;
    two_columns.columns = 2;
    size_t lost_count = 0;
    WordInfo info;
    for (const std::u32string last : {U"", U"end"}) {
        Document document({std::u32string(U"start"), last});
        CHECK(text_of(format_word(document, WordInfo(), lost_count)) == "start\r\n" + to_utf8(last));   // No section, no break.
        document.has_section_table = document.has_final_section = true;
        document.final_section = two_columns;
        std::string saved = format_word(document, WordInfo(), lost_count);
        CHECK(text_of(saved) == "start\r\n" + to_utf8(last) + "\f");
        // Opening shows the text as it was; what is typed at the end stays in the section.
        Document reopened = parse_word(saved, info);
        CHECK(info.not_understood.empty());
        CHECK(reopened.size() == 2 && reopened[1] == last);
        CHECK(reopened.has_final_section && reopened.final_section == two_columns);
        CHECK(text_of(format_word(reopened, info, lost_count)) == text_of(saved));   // Never a second break.
        reopened.insert(reopened.end(), U" more");
        saved = format_word(reopened, info, lost_count);
        CHECK(text_of(saved) == "start\r\n" + to_utf8(last) + " more\f");
    }
    // With notes, each note must still be found where its reference points.
    Editor editor;
    editor.type(U"text"); editor.insert_note(); editor.type(U"note one");
    editor.place_cursor({0, 0}); editor.insert_note(); editor.type(U"note two");
    SectionPatch columns;
    columns[static_cast<size_t>(SectionField::Columns)] = 2;
    editor.place_cursor({0, 1}); editor.format_section(columns);
    editor.set_bookmark("Here");
    const std::string saved = format_word(editor.document(), WordInfo(), lost_count);
    CHECK(text_of(saved) == "\5text\5\f\r\n\5 note two\r\n\5 note one\r\n");
    const Document reopened = parse_word(saved, info);
    CHECK(info.not_understood.empty());
    CHECK(reopened.size() == editor.document().size());
    for (size_t paragraph = 0; paragraph < reopened.size(); ++paragraph) {
        CHECK(reopened[paragraph] == editor.document()[paragraph]);
        CHECK(reopened.anchors(paragraph).size() == editor.document().anchors(paragraph).size());
    }
}

// Bad metadata must discard all sections, keeping text and both kinds of formatting intact.
TEST(damaged_section_tables_only_lose_sections) {
    const std::string original = section_test_file();
    const size_t table_at = original.size() - 128;
    const size_t format_at = table_at - 128; // SEP is the file page immediately before SETB.
    const size_t second_entry = table_at + 4 + 10; // SETB header plus the first SED
    const size_t closing_entry = table_at + 4 + 4 * 10; // Four real SEDs precede the dummy.
    std::string without_sections = original;
    section_test_field(without_sections, 24, original.size() / 128); // pnSetb = pnPgtb
    WordInfo info;
    const Document expected = parse_word(without_sections, info);
    // Each case changes one count, text position, property length or file pointer.
    // Damage the second entry too, so accepting a valid prefix cannot pass.
    const std::vector<std::string> damaged_files = [&] {
        std::vector<std::string> files;
        // Construct independently damaged files while keeping the fixture unchanged.
        auto damaged_field = [&](size_t offset, uint32_t value, size_t width = 2) {
            std::string damaged = original;
            section_test_field(damaged, offset, value, width);
            files.push_back(std::move(damaged));
        };
        damaged_field(table_at, 0);
        damaged_field(table_at, 1);
        damaged_field(table_at, 3);             // A plausible count omits the real closing dummy.
        damaged_field(table_at, 65535);
        damaged_field(second_entry, 0, 4);      // Second SED cp goes backwards.
        damaged_field(second_entry, 3, 4);      // cp lies in text but does not follow a form feed.
        damaged_field(second_entry, 100, 4);    // cp beyond the document.
        damaged_field(second_entry, 0xFFFFFFFF, 4); // cp must not overflow into a matching position.
        damaged_field(format_at + 19, 255, 1);   // SEP cch runs into SETB.
        damaged_field(format_at + 19, 0, 1);     // SEP cch must include at least one property byte.
        damaged_field(second_entry + 6, 1, 4);     // fcSep points into the header.
        damaged_field(second_entry + 6, table_at, 4); // fcSep points into SETB.
        damaged_field(second_entry + 6, original.size() + 1, 4);
        damaged_field(closing_entry + 6, format_at, 4); // Missing closing dummy.
        damaged_field(22, 1);                   // pnSep overlaps the text/formatting area.
        damaged_field(24, 65535);               // pnSetb outside the file.
        damaged_field(26, 65535);               // pnPgtb outside the file.
        damaged_field(26, table_at / 128 - 1);   // pnPgtb before pnSetb.
        files.push_back(original.substr(0, table_at + 10)); // Truncated SETB, but text/formatting survive.
        return files;
    }();
    for (const auto& damaged : damaged_files) {
        const Document opened = parse_word(damaged, info);
        CHECK(section_positions(opened).empty());
        CHECK(same(opened, expected));
    }
}

// NEWS has four sections, with column counts 1, 4, 1 and 2 in its SEP records.
TEST(word_news_section_numbers_and_columns) {
    NEEDS_SAMPLES
    WordInfo info;
    const Document document = parse_word(sample("NEWS"), info);
    const auto positions = section_positions(document);
    CHECK(positions.size() == 3);
    if (positions.size() != 3) return;
    CHECK(document.has_final_section && document.final_section.columns == 2);
    const int columns[] = {1, 4, 1, 2};
    for (size_t section = 0; section < positions.size(); ++section) {
        const Position position = positions[section];
        // FormatBytes omits SEP's length byte: record byte 18 has index 17 here.
        CHECK(document.section_format(document[position.paragraph][position.offset]).columns == static_cast<unsigned>(columns[section]));
        const SectionStart following = document.section_after(position);
        CHECK(following.number == section + 2);
        CHECK(following.columns == columns[section + 1]);
        CHECK(!following.is_empty);
    }
}

// These samples' final form feed really ends a section, with no text following it.
TEST(word_october_and_winners_end_in_section_breaks) {
    NEEDS_SAMPLES
    for (const auto& name : {"OCTOBER", "WINNERS"}) {
        WordInfo info;
        const Document document = parse_word(sample(name), info);
        const auto positions = section_positions(document);
        CHECK(positions.empty()); // It closes the only section, so it is kept beside the text.
        CHECK(document.has_section_table && document.has_final_section);
        size_t lost_count = 0;
        const std::string bytes = sample(name), saved = format_word(document, info, lost_count);
        CHECK(saved.substr(128, text_end_of(saved) - 128) == bytes.substr(128, text_end_of(bytes) - 128));
    }
}

TEST(dos_text_reads_as_code_page_437) {
    Document document = parse_text("\xC9\xCD\xBB caf\x82");   // box corner, line, corner; e-acute
    CHECK(document[0] == U"\u2554\u2550\u2557 caf\u00E9");
}

TEST(word_samples_are_recognised) {
    NEEDS_SAMPLES
    for (auto sample_name : kWordSamples) CHECK(is_word_file(sample(sample_name)));
    for (auto sample_name : kTextSamples) CHECK(!is_word_file(sample(sample_name)));
}

TEST(word_samples_open_with_all_their_text) {
    NEEDS_SAMPLES
    for (auto sample_name : kWordSamples) {
        std::string bytes = sample(sample_name);
        WordInfo info;
        Document document = parse_word(bytes, info);
        std::string_view text(bytes.data() + 128, text_end_of(bytes) - 128);
        size_t paragraph_marks = 0, page_breaks = 0, character_count = 0;
        for (size_t text_index = 0; text_index < text.size(); ++text_index) {
            if (text[text_index] == '\r' && text_index + 1 < text.size() && text[text_index + 1] == '\n') ++paragraph_marks;
            if (text[text_index] == '\f') ++page_breaks;
        }
        for (const auto& paragraph : document.paragraphs()) character_count += paragraph.size();
        if (document.has_final_section) --page_breaks; // The one closing the last section is not in the text.
        CHECK(document.size() == paragraph_marks + page_breaks + 1);              // a paragraph per mark, plus the last
        CHECK(character_count + document.has_final_section == text.size() - 2 * paragraph_marks); // every other byte is a character
        if (document.size() != paragraph_marks + page_breaks + 1) std::printf("  in %s\n", sample_name);
    }
}

TEST(word_letter_has_its_formatting) {
    NEEDS_SAMPLES
    WordInfo info;
    Document document = parse_word(sample("LETTER"), info);
    CHECK(info.code_page == 437);
    CHECK(info.has_summary);   // summary info, not kept on save yet
    size_t field_count = 0, formatted_count = 0;
    for (size_t paragraph = 0; paragraph < document.size(); ++paragraph)
        for (size_t char_index = 0; char_index < document[paragraph].size(); ++char_index) {
            if (is_field(document.char_format(paragraph, char_index))) {
                ++field_count;
                CHECK(document[paragraph][char_index] == 2);   // the date field (libwps: 2 = current date)
            }
            if (!document.char_format(paragraph, char_index).empty()) ++formatted_count;
        }
    CHECK(field_count == 1);
    CHECK(formatted_count > 0);
}

TEST(word_code_page_850_sample) {
    NEEDS_SAMPLES
    WordInfo info;
    parse_word(sample("CHARTEST"), info);
    CHECK(info.code_page == 850);
}

TEST(word_saved_text_matches_word_byte_for_byte) {
    NEEDS_SAMPLES
    for (auto sample_name : kWordSamples) {
        std::string original = sample(sample_name);
        WordInfo info;
        Document document = parse_word(original, info);
        size_t lost_count = 0;
        std::string saved = format_word(document, info, lost_count);
        CHECK(lost_count == 0);
        CHECK(saved.size() % 128 == 0);
        CHECK(text_end_of(saved) == text_end_of(original));
        CHECK(saved.compare(128, text_end_of(original) - 128, original, 128, text_end_of(original) - 128) == 0);
        CHECK(saved.compare(0x1E, 0x60 - 0x1E, original, 0x1E, 0x60 - 0x1E) == 0);   // style sheet name
        CHECK(saved[0x74] == 7 && saved[0x7E] == original[0x7E]);                // version, code page
    }
}

TEST(word_saved_formatting_reads_back_the_same) {
    NEEDS_SAMPLES
    for (auto sample_name : kWordSamples) {
        WordInfo info;
        Document document = parse_word(sample(sample_name), info);
        size_t lost_count = 0;
        WordInfo reopened_info;
        Document reopened = parse_word(format_word(document, info, lost_count), reopened_info);
        // Compare stored characters because marker pool indices are local to each document.
        // Character, mark and paragraph formatting must still match exactly.
        CHECK(document.size() == reopened.size());
        if (document.size() != reopened.size()) continue;
        for (size_t paragraph = 0; paragraph < document.size(); ++paragraph) {
            CHECK(document[paragraph].size() == reopened[paragraph].size());
            CHECK(document.para_format(paragraph) == reopened.para_format(paragraph));
            CHECK(document.mark_format(paragraph) == reopened.mark_format(paragraph));
            if (document[paragraph].size() != reopened[paragraph].size()) continue;
            for (size_t offset = 0; offset < document[paragraph].size(); ++offset) {
                CHECK(stored_char(document[paragraph][offset]) == stored_char(reopened[paragraph][offset]));
                CHECK(document.char_format(paragraph, offset) == reopened.char_format(paragraph, offset));
            }
        }
        CHECK(reopened_info.has_summary == info.has_summary);
    }
}

TEST(word_last_paragraph_ends_one_past_the_text) {
    NEEDS_SAMPLES
    // Word's own files end the last paragraph's FOD at fcMac + 1; ours too.
    for (const std::string& bytes : {sample("LETTER"), [] {
             WordInfo info; size_t lost_count;
             return format_word(parse_word(sample("LETTER"), info), info, lost_count); }()}) {
        size_t para_format_page = static_cast<unsigned char>(bytes[18]) | static_cast<unsigned char>(bytes[19]) << 8;
        size_t footnote_page = static_cast<unsigned char>(bytes[20]) | static_cast<unsigned char>(bytes[21]) << 8;
        std::string_view last_page(bytes.data() + (footnote_page - 1) * 128, 128);
        CHECK(footnote_page > para_format_page);
        size_t run_count = static_cast<unsigned char>(last_page[127]);
        size_t last_run_at = 4 + 6 * (run_count - 1);
        uint32_t run_end = static_cast<unsigned char>(last_page[last_run_at]) | static_cast<unsigned char>(last_page[last_run_at + 1]) << 8;
        CHECK(run_end == text_end_of(bytes) + 1);
    }
}

TEST(word_new_document_saves_and_reopens) {
    Editor editor;
    editor.type(U"Dear neighbor,");
    editor.enter();
    editor.type(U"caf\u00E9 \u2554\u2550\u2557");
    auto path = std::filesystem::temp_directory_path() / "ep-test.doc";
    CHECK(editor.save(path.string(), Editor::file_format_for(path.string()),
                [](const std::string&) { return true; }).empty());
    CHECK(editor.file_format() == Editor::FileFormat::Word);
    std::string bytes = read_file(path.string());
    CHECK(is_word_file(bytes));
    CHECK(bytes[0x74] == 7);                          // Word 5.5
    CHECK(static_cast<unsigned char>(bytes[0x7E]) == 0xB5 && bytes[0x7F] == 1);   // code page 437
    Editor reopened;
    reopened.load(path.string());
    CHECK(reopened.file_format() == Editor::FileFormat::Word);
    CHECK(reopened.document().size() == 2);
    CHECK(reopened.document()[1] == U"caf\u00E9 \u2554\u2550\u2557");
    std::filesystem::remove(path);
}

TEST(word_characters_outside_the_code_page_become_question_marks) {
    Document document({std::u32string(U"price \u20AC5")});   // euro sign: not in code page 437
    size_t lost_count = 0;
    WordInfo info;
    std::string bytes = format_word(document, info, lost_count);
    CHECK(lost_count == 1);
    WordInfo reopened_info;
    CHECK(parse_word(bytes, reopened_info)[0] == U"price ?5");
}

TEST(typed_text_takes_the_formatting_before_it) {
    NEEDS_SAMPLES
    WordInfo info;
    Document document = parse_word(sample("LETTER"), info);
    // Find a formatted character and type right after it.
    for (size_t paragraph = 0; paragraph < document.size(); ++paragraph)
        for (size_t char_index = 0; char_index < document[paragraph].size(); ++char_index)
            if (!document.char_format(paragraph, char_index).empty() && !is_field(document.char_format(paragraph, char_index))) {
                FormatBytes expected = document.char_format(paragraph, char_index);
                document.insert({paragraph, char_index + 1}, U"xyz");
                CHECK(document.char_format(paragraph, char_index + 1) == expected && document.char_format(paragraph, char_index + 3) == expected);
                return;
            }
    CHECK(false);
}

TEST(text_inserted_beside_a_field_is_ordinary_text) {
    // One bold date field: byte 1 is bold, byte 3 holds the field mark.
    const FormatBytes bold_field("\0\x01\x18\x40", 4);
    std::vector<ParagraphData> paragraphs(1);
    paragraphs[0].text = U"\x02";
    paragraphs[0].char_formats = {bold_field};
    Document document(std::move(paragraphs));
    document.insert({0, 1}, U"after");
    document.insert({0, 0}, U"before");
    CHECK(document[0] == U"before\x02" U"after");
    for (size_t char_index = 0; char_index < document[0].size(); ++char_index) {
        const auto& format = document.char_format(0, char_index);
        CHECK(is_field(format) == (char_index == 6));                 // only the field itself
        CHECK(character_value(format, CharacterField::Bold) == 1);   // the rest is still copied
    }
}

TEST(joining_paragraphs_keeps_the_second_mark) {
    std::vector<ParagraphData> paragraphs(2);
    paragraphs[0].text = U"one";
    paragraphs[0].para_format = "A";
    paragraphs[1].text = U"two";
    paragraphs[1].para_format = "B";
    Document document(std::move(paragraphs));
    document.erase_before({1, 0});
    CHECK(document.size() == 1 && document[0] == U"onetwo" && document.para_format(0) == "B");
    document.split({0, 3});
    CHECK(document.para_format(0) == "B" && document.para_format(1) == "B");
}

TEST(new_line_character_breaks_the_line) {
    auto lines = wrap(U"ab\vcd", 0, 40);
    CHECK(lines.size() == 2);
    CHECK(lines[0].length == 3 && !lines[0].last);
    CHECK(lines[1].start == 3 && lines[1].last);
}

TEST(save_format_follows_the_name) {
    using FileFormat = Editor::FileFormat;
    CHECK(Editor::file_format_for("a.doc") == FileFormat::Word);
    CHECK(Editor::file_format_for("A.DOC") == FileFormat::Word);
    CHECK(Editor::file_format_for("a.txt") == FileFormat::Text);
    CHECK(Editor::file_format_for("notes") == FileFormat::Text);
    CHECK(Editor::file_format_for("README.md") == FileFormat::Text);
    CHECK(Editor::file_format_for("dir.doc/notes") == FileFormat::Text);
}

TEST(save_writes_the_format_asked_even_against_the_name) {
    auto path = std::filesystem::temp_directory_path() / "ep-test.bak";
    Editor editor;
    editor.type(U"kept as Word");
    editor.save(path.string(), Editor::FileFormat::Word);
    CHECK(is_word_file(read_file(path.string())));
    Editor reopened;
    reopened.load(path.string());
    CHECK(reopened.file_format() == Editor::FileFormat::Word);   // opening goes by contents, not name
    editor.save(path.string(), Editor::FileFormat::Text, [](const std::string&) { return true; });
    CHECK(read_file(path.string()) == "kept as Word\n");
    std::filesystem::remove(path);
}

TEST(new_document_starts_as_word_and_named_one_follows_its_name) {
    Editor editor;
    CHECK(editor.file_format() == Editor::FileFormat::Word);
    editor.set_filename("notes.md");
    CHECK(editor.file_format() == Editor::FileFormat::Text);
    editor.set_filename("LETTER.DOC");
    CHECK(editor.file_format() == Editor::FileFormat::Word);
}

TEST(damaged_word_files_fail_cleanly) {
    NEEDS_SAMPLES
    // Cut and corrupted copies of every sample must open or give an error,
    // never crash.
    size_t tried = 0;
    const size_t cut_step = kSlowComputer ? 1999 : 61, damage_step = kSlowComputer ? 151 : 7;
    for (auto sample_name : kWordSamples) {
        std::string original = sample(sample_name);
        for (size_t length = 128; length < original.size(); length += cut_step) {
            std::string damaged = original.substr(0, length);
            try { WordInfo info; parse_word(damaged, info); } catch (const std::runtime_error&) {}
            ++tried;
        }
        for (size_t damaged_at = 0; damaged_at < original.size(); damaged_at += damage_step) {
            std::string damaged = original;
            damaged[damaged_at] = static_cast<char>(damaged[damaged_at] ^ 0xA5);
            try { WordInfo info; if (is_word_file(damaged)) parse_word(damaged, info); } catch (const std::runtime_error&) {}
            ++tried;
        }
    }
    CHECK(tried > (kSlowComputer ? 100 : 1000));
}

// --- Character formatting, selection and printer fonts ----------------------

// The starting bytes have unknown bits set on purpose: they must survive.
TEST(character_attributes_set_clear_preserve_unknown_bits) {
    using Field = CharacterField;
    FormatBytes original("\x57\xfc\x14\x48\xab\0\xfe", 7);
    for (auto field : {Field::Bold, Field::Italic, Field::Underline, Field::Strike, Field::DoubleUnderline,
                   Field::Hidden, Field::Capitals, Field::SmallCapitals}) {
        auto turned_on = character_change(original, field, 1);
        CHECK(character_value(turned_on, field) == 1);
        CHECK(is_field(turned_on));
        CHECK(turned_on[0] == original[0] && turned_on[4] == original[4] && turned_on[6] == original[6]);
        CHECK(character_change(turned_on, field, 0) == original);
    }
    auto changed = character_change(original, Field::Font, 17);
    CHECK(character_value(changed, Field::Font) == 17);
    CHECK((format_byte(changed, 1) & 3) == (format_byte(original, 1) & 3));
    changed = character_change(changed, Field::Size, 19);
    CHECK(character_value(changed, Field::Size) == 19);
    CHECK(size_label(changed) == "9.5 pt");
    for (int baseline : {-128, -6, 0, 6, 127}) {
        auto changed = character_change(original, Field::Baseline, baseline);
        CHECK(character_value(changed, Field::Baseline) == baseline);
        CHECK(changed.substr(0, 5) == original.substr(0, 5) && changed[6] == original[6]);
    }
    changed = character_change(original, Field::Capitals, 1);
    changed = character_change(changed, Field::SmallCapitals, 1);
    CHECK(!character_value(changed, Field::Capitals) && character_value(changed, Field::SmallCapitals));
    CHECK(character_change(changed, Field::Capitals, 0) == changed);
}

// Word leaves out trailing default bytes. Changing a later byte must fill in
// the ones left out with their defaults (24 half points for the size).
TEST(short_formatting_fills_in_only_needed_defaults) {
    using Field = CharacterField;
    for (size_t length = 0; length < 6; ++length) {
        FormatBytes short_format;
        for (size_t byte_index = 0; byte_index < length; ++byte_index)
            short_format.push_back(static_cast<char>(byte_index == 2 ? 24 : 0));
        CHECK(character_value(short_format, Field::Size) == 24);
        auto lowered = character_change(short_format, Field::Baseline, -6);
        CHECK(lowered.size() == 6 && format_byte(lowered, 2) == 24);
        CHECK(lowered.substr(0, short_format.size()) == short_format);
        CHECK(character_value(lowered, Field::Baseline) == -6);
        auto underlined = character_change(short_format, Field::Underline, 1);
        CHECK(format_byte(underlined, 2) == 24);
        CHECK(character_value(underlined, Field::Underline));
    }
    CHECK(character_change({}, Field::Bold, 0).empty());
}

TEST(selection_edges_reversal_and_paragraph_marks) {
    Editor editor;
    editor.type(U"abc");
    editor.enter();
    editor.type(U"def");
    editor.doc_start();
    editor.select(true);
    editor.right();
    editor.right();
    CHECK(editor.selected({0, 0}) && editor.selected({0, 1}) && !editor.selected({0, 2}));
    editor.left();
    editor.left();
    CHECK(!editor.has_selection());
    editor.doc_end();
    editor.select(false);
    editor.select(true);
    editor.doc_start();
    CHECK(editor.selected({0, 3}) && editor.selected({1, 2}) && !editor.selected({1, 3}));
    editor.format_character(CharacterField::Bold, 1);
    CHECK(character_value(editor.document().mark_format(0), CharacterField::Bold));
    CHECK(!character_value(editor.document().mark_format(1), CharacterField::Bold));
    editor.type(U"X");
    CHECK(editor.document().size() == 1 && editor.document()[0] == U"X");
    CHECK(character_value(editor.document().char_format(0, 0), CharacterField::Bold));
}

TEST(selection_movement_home_end_and_vertical) {
    Editor editor;
    editor.type(U"abc");
    editor.enter();
    editor.type(U"def");
    editor.doc_start();
    editor.select(true);
    editor.line_end();
    CHECK(editor.has_selection() && !editor.selected({0, 3}));
    editor.down();
    CHECK(editor.selected({0, 3}) && editor.selected({1, 2}));
    editor.up();
    editor.line_start();
    CHECK(!editor.has_selection());
    editor.select(false);
    editor.doc_end();
    editor.select(true);
    editor.line_start();
    editor.delete_char();
    CHECK(editor.document()[1].empty());
    editor.doc_start();
    editor.select(true);
    editor.down();
    editor.backspace();
    CHECK(editor.document().size() == 1);
}

TEST(empty_selection_is_cleared_by_every_edit) {
    enum class Edit { Typing, Enter, Backspace, Delete };
    for (bool reverse_movement : {false, true}) {
        for (auto edit : {Edit::Typing, Edit::Enter, Edit::Backspace, Edit::Delete}) {
            Editor editor;
            editor.type(U"ab");
            editor.doc_start();
            if (edit == Edit::Backspace) editor.right();
            editor.select(true);
            if (reverse_movement) {
                editor.right();
                editor.select(true);
                editor.left();
            } else if (edit != Edit::Backspace) {
                editor.line_start();
            }
            CHECK(!editor.has_selection());
            switch (edit) {
                case Edit::Typing: editor.type(U'h'); break;
                case Edit::Enter: editor.enter(); break;
                case Edit::Backspace: editor.backspace(); break;
                case Edit::Delete: editor.delete_char(); break;
            }
            CHECK(!editor.has_selection());
            const std::u32string_view remaining = edit == Edit::Typing ? U"ello" : U"hello";
            for (char32_t character : remaining) editor.type(character);
            CHECK(!editor.has_selection());
            if (edit == Edit::Typing) CHECK(editor.document()[0] == U"helloab");
            else if (edit == Edit::Enter) {
                CHECK(editor.document().size() == 2);
                CHECK(editor.document()[0].empty());
                if (editor.document().size() == 2) CHECK(editor.document()[1] == U"helloab");
            } else CHECK(editor.document()[0] == U"hellob");
        }
    }
}

TEST(empty_selection_is_cleared_when_deletion_cannot_move) {
    for (bool at_end : {false, true}) {
        Editor editor;
        editor.type(U"ab");
        if (!at_end) editor.doc_start();
        editor.select(true);
        if (at_end) editor.delete_char();
        else editor.backspace();
        editor.right();
        CHECK(!editor.has_selection());
        editor.type(U"hello");
        CHECK(editor.document()[0] == (at_end ? U"abhello" : U"ahellob"));
    }
}

namespace {

void load_editor_document(Editor& editor, std::vector<ParagraphData> paragraphs) {
    const auto path = std::filesystem::temp_directory_path() / "ep-editor-format-test.doc";
    size_t lost_count = 0;
    write_file(path.string(), format_word(Document(std::move(paragraphs)), WordInfo(), lost_count));
    CHECK(lost_count == 0);
    editor.load(path.string());
    std::filesystem::remove(path);
}

}  // namespace

TEST(current_format_matches_typing_and_enter) {
    const FormatBytes bold = character_change({}, CharacterField::Bold, 1);
    const FormatBytes italic = character_change({}, CharacterField::Italic, 1);
    const FormatBytes underline = character_change({}, CharacterField::Underline, 1);
    enum class Place { Start, Between, End, Empty, Selection, ReverseSelection, Mark, Pending };
    for (auto place : {Place::Start, Place::Between, Place::End, Place::Empty,
                       Place::Selection, Place::ReverseSelection, Place::Mark, Place::Pending}) {
        for (bool split_paragraph : {false, true}) {
            Editor editor;
            load_editor_document(editor, {{U"ab", {bold, italic}, underline, {}},
                                          {U"", {}, underline, {}}, {U"c", {}, {}, {}}});
            FormatBytes expected = bold;
            if (place == Place::Between || place == Place::Pending) editor.right();
            if (place == Place::End || place == Place::Mark) {
                editor.right();
                editor.right();
                expected = italic;
            }
            if (place == Place::Empty) {
                editor.right();
                editor.right();
                editor.right();
                expected = underline;
            }
            if (place == Place::Selection) {
                editor.select(true);
                editor.right();
            }
            if (place == Place::ReverseSelection) {
                editor.right();
                editor.select(true);
                editor.left();
            }
            if (place == Place::Mark) {
                editor.select(true);
                editor.right();
                expected = underline;
            }
            if (place == Place::Pending) {
                editor.format_character(CharacterField::Underline, 1);
                expected = character_change(bold, CharacterField::Underline, 1);
            }
            CHECK(editor.current_format() == expected);
            if (split_paragraph) {
                editor.enter();
                CHECK(editor.document().mark_format(editor.cursor().paragraph) == expected);
            }
            editor.type(U'Q');
            CHECK(editor.document().char_format(editor.cursor().paragraph, editor.cursor().offset - 1) == expected);
            CHECK(editor.current_format() == expected);
        }
    }
}

TEST(editor_typing_near_fields_keeps_only_ordinary_formatting) {
    const FormatBytes field_format("\x57\x1d\x14\x49\xab\0\xfe", 7);
    const FormatBytes ordinary_format = without_field_mark(field_format);
    enum class Route { Before, After, EnterBefore, Replace, ReverseReplace, Pending };
    for (char32_t field_character : {U'\x01', U'\x02'}) {
        for (auto route : {Route::Before, Route::After, Route::EnterBefore,
                           Route::Replace, Route::ReverseReplace, Route::Pending}) {
            Editor editor;
            load_editor_document(editor, {{std::u32string(2, field_character),
                                          {field_format, field_format}, {}, {}}});
            const FormatBytes saved_field = editor.document().char_format(0, 0);
            CHECK(saved_field == field_format);
            FormatBytes expected = ordinary_format;
            if (route == Route::After || route == Route::Pending) editor.right();
            if (route == Route::EnterBefore) {
                editor.enter();
                CHECK(editor.document().mark_format(1) == ordinary_format);
            }
            if (route == Route::Replace) {
                editor.select(true);
                editor.right();
            }
            if (route == Route::ReverseReplace) {
                editor.right();
                editor.select(true);
                editor.left();
            }
            if (route == Route::Pending) {
                editor.format_character(CharacterField::Italic, 1);
                expected = character_change(ordinary_format, CharacterField::Italic, 1);
            }
            CHECK(editor.current_format() == expected);
            editor.type(U'h');
            editor.type(U"ello");
            const size_t paragraph = editor.cursor().paragraph;
            const size_t text_start = route == Route::After || route == Route::Pending ? 1 : 0;
            CHECK(editor.document()[paragraph].substr(text_start, 5) == U"hello");
            for (size_t char_index = text_start; char_index < text_start + 5; ++char_index)
                CHECK(editor.document().char_format(paragraph, char_index) == expected);
            for (size_t char_index = 0; char_index < editor.document()[paragraph].size(); ++char_index) {
                if (editor.document()[paragraph][char_index] == field_character)
                    CHECK(editor.document().char_format(paragraph, char_index) == saved_field);
            }
            CHECK(editor.current_format() == expected);
        }
    }
}

TEST(pending_format_survives_typing_enter_but_resets_on_movement) {
    using Field = CharacterField;
    Editor editor;
    editor.format_character(Field::Bold, 1);
    CHECK(!editor.modified() && editor.document()[0].empty());
    editor.type(U"ab");
    editor.enter();
    editor.type(U"c");
    CHECK(character_value(editor.document().char_format(0, 1), Field::Bold));
    CHECK(character_value(editor.document().char_format(1, 0), Field::Bold));
    editor.format_character(Field::Italic, 1);
    editor.left();
    CHECK(!character_value(editor.current_format(), Field::Italic));
    editor.select(true);
    editor.doc_start();
    editor.format_character(Field::Bold, 0);
    CHECK(!character_value(editor.document().char_format(0, 0), Field::Bold));
    editor.select(false);
    editor.clear();
    CHECK(!character_value(editor.current_format(), Field::Bold));
}

TEST(formatting_changes_only_selected_field_and_roundtrips_word) {
    using Field = CharacterField;
    Editor editor;
    editor.type(U"abc");
    editor.doc_start();
    editor.select(true);
    editor.right();
    editor.format_character(Field::Italic, 1);
    editor.select(false);
    editor.doc_start();
    editor.select(true);
    editor.doc_end();
    for (auto field : {Field::Bold, Field::Underline, Field::DoubleUnderline, Field::Strike, Field::SmallCapitals, Field::Hidden})
        editor.format_character(field, 1);
    editor.format_character(Field::Font, 63);
    editor.format_character(Field::Size, 19);
    editor.format_character(Field::Baseline, -6);
    CHECK(character_value(editor.document().char_format(0, 0), Field::Italic));
    CHECK(!character_value(editor.document().char_format(0, 1), Field::Italic));
    size_t lost_count = 0;
    WordInfo info;
    auto bytes = format_word(editor.document(), info, lost_count);
    auto reopened = parse_word(bytes, info);
    for (size_t char_index = 0; char_index < 3; ++char_index)
        CHECK(reopened.char_format(0, char_index) == editor.document().char_format(0, char_index));
    editor.select(false);
    editor.doc_end();
    editor.type(U"d");
    editor.enter();
    editor.backspace();
    CHECK(editor.document().char_format(0, 3) == reopened.char_format(0, 2));
}

TEST(printer_fonts_and_ribbon_values_preserve_unknown_codes) {
    auto printer = parse_printer("ep-printer-fonts 1\nname \"Test fixture\"\nfont 0 \"Fixed\" 10 24\nfont 7 \"Second\" 12 20\n");
    CHECK(printer.fonts.size() == 2 && printer.fonts[1].pitch == 12);
    CHECK(font_label(printer, {}) == "Fixed");
    CHECK(size_label({}) == "12 pt");
    auto format = character_change({}, CharacterField::Font, 7);
    CHECK(font_label(printer, format) == "Second");
    format = character_change(format, CharacterField::Font, 63);
    CHECK(font_label(printer, format) == "Unknown font 63");
    CHECK(character_value(format, CharacterField::Font) == 63);
    for (const auto& bad_description : {"", "ep-printer-fonts 2\n", "ep-printer-fonts 1\nname T\nfont 64 X 10 24\n",
                           "ep-printer-fonts 1\nname T\nfont 0 X 10 24\nfont 0 Y 12 20\n",
                           "ep-printer-fonts 1\nname T\nfont 0 X 0 24\n",
                           "ep-printer-fonts 1\nname T\nfont 0 X 10 24\ncode 27\n"}) {
        bool rejected = false;
        try { parse_printer(bad_description); } catch (const std::runtime_error&) { rejected = true; }
        CHECK(rejected);
    }
}

TEST(ribbon_follows_cursor_across_mixed_runs_and_selection) {
    Editor editor;
    editor.type(U"ab");
    editor.doc_start();
    editor.select(true);
    editor.right();
    editor.format_character(CharacterField::Bold, 1);
    CHECK(character_value(editor.current_format(), CharacterField::Bold));
    editor.select(false);
    editor.doc_start();
    CHECK(character_value(editor.current_format(), CharacterField::Bold));
    editor.select(true);
    editor.right();
    CHECK(character_value(editor.current_format(), CharacterField::Bold));
    editor.type(U"X");
    CHECK(character_value(editor.document().char_format(0, 0), CharacterField::Bold));
    CHECK(!character_value(editor.document().char_format(0, 1), CharacterField::Bold));
}

// The samples hold the kinds of short formatting the format notes describe.
TEST(word_samples_contain_short_formatting) {
    NEEDS_SAMPLES
    WordInfo info;
    auto letter = parse_word(sample("LETTER"), info);
    CHECK(format_byte(letter.char_format(0, 0), 2) == 20);
    auto memo = parse_word(sample("MEMO"), info);
    bool found_empty = false, found_short_bold = false, found_hidden = false;
    for (size_t paragraph = 0; paragraph < memo.size(); ++paragraph) {
        for (size_t char_index = 0; char_index < memo[paragraph].size(); ++char_index) {
            const auto& format = memo.char_format(paragraph, char_index);
            found_empty |= format.empty();
            found_short_bold |= format == FormatBytes("\0\1", 2);
            found_hidden |= format == FormatBytes("\0\0\x18\x80", 4);
        }
    }
    CHECK(found_empty && found_short_bold && found_hidden);
}

// Formatting classification describes kinds rather than palette colours.
TEST(formatting_kinds_follow_groups) {
    using Kind = CharacterKind;
    CHECK(character_kind({}) == Kind::Normal);
    for (CharacterField field : {CharacterField::Bold, CharacterField::Underline, CharacterField::Capitals})
        CHECK(character_kind(character_change({}, field, 1)) == Kind::Normal);
    // One attribute and the formatting group it should select.
    struct Example { CharacterField field; int value; Kind kind; };
    const Example examples[] = {
        {CharacterField::Italic, 1, Kind::Italic}, {CharacterField::DoubleUnderline, 1, Kind::DoubleUnderline},
        {CharacterField::Strike, 1, Kind::Strike}, {CharacterField::SmallCapitals, 1, Kind::CapitalsBaseline},
        {CharacterField::Baseline, 6, Kind::CapitalsBaseline}, {CharacterField::Baseline, -6, Kind::CapitalsBaseline},
        {CharacterField::Hidden, 1, Kind::Hidden},
    };
    for (const auto& example : examples) {
        auto format = character_change({}, example.field, example.value);
        CHECK(character_kind(format) == example.kind);
        format = character_change(format, CharacterField::Bold, 1);
        format = character_change(format, CharacterField::Underline, 1);
        CHECK(character_kind(format) == example.kind);
        for (const auto& other : examples) {
            const bool same_group = example.kind == other.kind;
            CHECK(character_kind(character_change(format, other.field, other.value)) ==
                  (same_group ? example.kind : Kind::Combination));
        }
    }
}

TEST(formatting_toggles_pending_and_mixed_selection) {
    for (CharacterField field : {CharacterField::Bold, CharacterField::Italic, CharacterField::Underline,
                                 CharacterField::DoubleUnderline, CharacterField::Strike}) {
        Editor editor;
        editor.format_character(CharacterField::Font, 17);
        editor.toggle_character(field);
        CHECK(character_value(editor.current_format(), field));
        CHECK(!editor.modified());
        editor.type(U"a");
        editor.toggle_character(field);
        editor.type(U"b");
        CHECK(character_value(editor.document().char_format(0, 0), field));
        CHECK(!character_value(editor.document().char_format(0, 1), field));
        editor.select(true);
        editor.doc_start();
        editor.toggle_character(field);
        CHECK(editor.has_selection());
        for (size_t offset = 0; offset < 2; ++offset) {
            CHECK(character_value(editor.document().char_format(0, offset), field));
            CHECK(character_value(editor.document().char_format(0, offset), CharacterField::Font) == 17);
        }
        editor.toggle_character(field);
        CHECK(editor.has_selection());
        for (size_t offset = 0; offset < 2; ++offset)
            CHECK(!character_value(editor.document().char_format(0, offset), field));
    }
}

TEST(formatting_toggle_includes_marks_and_preserves_fields) {
    const FormatBytes bold = character_change({}, CharacterField::Bold, 1);
    const FormatBytes field_format = character_change(FormatBytes("\0\0\x18\x40", 4), CharacterField::Bold, 1);
    Editor editor;
    load_editor_document(editor, {{U"a", {bold}, {}, {}}, {U"\x01", {field_format}, {}, {}}});
    editor.select(true);
    editor.doc_end();
    editor.toggle_character(CharacterField::Bold);
    CHECK(character_value(editor.document().mark_format(0), CharacterField::Bold));
    CHECK(is_field(editor.document().char_format(1, 0)));
    editor.toggle_character(CharacterField::Bold);
    CHECK(!character_value(editor.document().mark_format(0), CharacterField::Bold));
    CHECK(!character_value(editor.document().char_format(1, 0), CharacterField::Bold));
    CHECK(is_field(editor.document().char_format(1, 0)));
    CHECK(editor.has_selection());
}

int main() {
    // Keep the last completed test visible when a slow target stops or stalls.
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    size_t skips = 0;
    for (const auto& test : registry()) {
        int before = failures;
        skipped = false;
        test.body();
        skips += skipped;
        std::printf("%s %s\n", failures != before ? "FAIL" : skipped ? "skip" : "ok  ", test.name);
    }
    std::printf("%zu tests, %d failures", registry().size(), failures);
    if (skips)
        std::printf(", %zu skipped: Word 5.5 samples not found in %s (see tests/samples/word55/README.md)",
                    skips, samples_dir().c_str());
    std::printf("\n");
    return failures ? 1 : 0;
}

// Explicit rules end the current page without consuming its body capacity.
TEST(explicit_break_pagination) {
    Layout layout;
    const PageSetup setup;
    layout.build(Document({U"\f\ftext"}), setup);
    CHECK(layout.page_of(0) == 1);
    CHECK(layout.page_of(1) == 2);
    CHECK(layout.page_of(2) == 3);
    CHECK(layout.line_on_page(2) == 1);
    CHECK(!layout.lines()[2].automatic_page);
    layout.build(Document({U"text\f"}), setup);
    CHECK(layout.pages() == 1);
    // A full page followed by a rule must not produce an intervening blank page.
    std::vector<std::u32string> paragraphs(54, U"text");
    paragraphs.back() += U'\f';
    paragraphs.push_back(U"next");
    layout.build(Document(paragraphs), setup);
    CHECK(layout.page_of(54) == 1);
    CHECK(layout.page_of(55) == 2);
    CHECK(layout.line_on_page(55) == 1);
    CHECK(!layout.lines()[55].automatic_page);
    // Thousands of paragraphs exercise the cached positions across many pages.
    paragraphs.assign(10000, U"text");
    paragraphs[60] += U'\f';
    layout.build(Document(paragraphs), setup);
    CHECK(layout.page_of(61) == 2);
    CHECK(layout.page_of(62) == 3);
    CHECK(layout.line_on_page(62) == 1);
    // Two pages before the break, then 9,939 lines filling 185 further pages.
    CHECK(layout.pages() == 187);
    layout.build(Document({std::u32string(1, kFirstSectionBreak), U"next"}), setup);
    CHECK(layout.page_of(1) == 2);
}

// Inserting a break replaces selection, keeps typing format, and round-trips in Word.
TEST(insert_page_break_editing) {
    Editor editor;
    editor.type(U"beforeafter");
    editor.doc_start();
    for (size_t movement = 0; movement < 6; ++movement) editor.right();
    editor.toggle_character(CharacterField::Bold);
    editor.page_break();
    CHECK(editor.document()[0] == U"before\f");
    CHECK(editor.document()[1] == U"after");
    CHECK((editor.cursor() == Position{1, 0}));
    CHECK(character_value(editor.document().char_format(0, 6), CharacterField::Bold) == 1);
    WordInfo info;
    size_t lost_count = 0;
    const Document reopened = parse_word(format_word(editor.document(), info, lost_count), info);
    CHECK(reopened[0] == U"before\f");
    CHECK(reopened[1] == U"after");
    CHECK(character_value(reopened.char_format(0, 6), CharacterField::Bold) == 1);
    editor.backspace();
    CHECK(editor.document().size() == 1);
    CHECK(editor.document()[0] == U"beforeafter");
    editor.page_break();
    editor.left();
    editor.left();
    editor.delete_char();
    CHECK(editor.document().size() == 1);
    CHECK(editor.document()[0] == U"beforeafter");
    editor.doc_start();
    editor.select(true);
    editor.right();
    editor.page_break();
    CHECK(editor.document()[0] == U"\f");
    CHECK(editor.document()[1] == U"eforeafter");
    editor.doc_end();
    editor.page_break();
    CHECK(editor.page_number() == 3);
    CHECK(editor.line_on_page() == 1);
    const std::string plain_text = format_text(editor.document());
    CHECK(plain_text.find('\f') != std::string::npos);
    CHECK(parse_text(plain_text)[0].find(U'\f') == std::u32string::npos);
}

// Missing preferences and every individual default agree with the initial screen.
TEST(settings_defaults) {
    const auto settings = parse_settings("");
    CHECK(!settings.view.ruler);
    CHECK(settings.view.ribbon);
    CHECK(settings.view.status_bar);
    CHECK(!show_all(settings.view));
    CHECK(settings.view.tabs);
    CHECK(!settings.view.paragraph_marks);
    CHECK(!settings.view.spaces);
    CHECK(settings.view.menu);
    CHECK(settings.view.window_borders);
    CHECK(settings.view.message_bar);
    CHECK(settings.view.horizontal_scroll);
    CHECK(settings.view.vertical_scroll);
    CHECK(settings.view.line_numbers);
    CHECK(parse_settings("# only comments\n").view == settings.view);
}

// Change every default, save through the document writer, and read all choices back.
TEST(settings_round_trip) {
    const auto settings = parse_settings(
        "ruler = on\nribbon = off\nstatus_bar = off\nshow_all = on\ntabs = off\n"
        "paragraph_marks = on\nspaces = on\nmenu = off\nwindow_borders = off\n"
        "message_bar = off\nhorizontal_scroll = off\nvertical_scroll = off\nline_numbers = off\n");
    CHECK(settings.view.ruler && show_all(settings.view) && settings.view.paragraph_marks && settings.view.spaces);
    CHECK(!settings.view.ribbon && !settings.view.status_bar && settings.view.tabs && !settings.view.menu);
    CHECK(!settings.view.window_borders && !settings.view.message_bar && !settings.view.horizontal_scroll);
    CHECK(!settings.view.vertical_scroll && !settings.view.line_numbers);
    const auto path = std::filesystem::temp_directory_path() / "ep-settings-round-trip.ini";
    write_file(path.string(), format_settings(settings));
    const auto reopened = parse_settings(read_file(path.string()));
    CHECK(reopened.view == settings.view);
    CHECK(format_settings(reopened) == format_settings(settings));
    std::filesystem::remove(path);
}

// Preserve future colour/key settings, comments and even unrecognised syntax in order.
TEST(settings_unknown_lines) {
    auto settings = parse_settings(
        "# personal choices\ncolor.text = blue\n\n future syntax here\n"
        "ruler = off # measuring\nshortcut.save = Ctrl+S\nruler = on\n");
    settings.view.ruler = false;
    const auto saved = format_settings(settings);
    CHECK(saved.find("# personal choices\ncolor.text = blue\n\n future syntax here\n") == 0);
    CHECK(saved.find("ruler = off # measuring\nshortcut.save = Ctrl+S\nruler = off\n") != std::string::npos);
    CHECK(!parse_settings(saved).view.ruler);
    CHECK(parse_settings(saved).view.ribbon);
}

// Invalid duplicates fall back per setting; whitespace and DOS line endings are accepted.
TEST(settings_bad_values) {
    const auto settings = parse_settings(
        "ruler = on\nruler = perhaps\nribbon = off\nribbon = 3\n"
        "tabs = \nspaces = ON\nmenu = false garbage\nstatus_bar = -1\n"
        "# show_all = on\nparagraph_marks = invalid\n"
        " window_borders = 0 \r\nmessage_bar = false # no bar\r\n"
        "horizontal_scroll = true\nvertical_scroll = 1\nline_numbers = off\n");
    CHECK(!settings.view.ruler && settings.view.ribbon && settings.view.tabs);
    CHECK(!settings.view.spaces && settings.view.menu && settings.view.status_bar);
    CHECK(!show_all(settings.view) && !settings.view.paragraph_marks);
    CHECK(!settings.view.window_borders && !settings.view.message_bar);
    CHECK(settings.view.horizontal_scroll && settings.view.vertical_scroll && !settings.view.line_numbers);
    CHECK(parse_settings(format_settings(settings)).view == settings.view);
}

// Display substitutions remain one cell and never feed back into wrapping or pagination.
TEST(view_symbols_keep_layout) {
    ViewSettings settings;
    CHECK(display_char(U'\t', false, settings) == U'\u2192');
    CHECK(display_char(U' ', false, settings) == U' ');
    settings.tabs = false;
    CHECK(display_char(U'\t', false, settings) == U' ');
    settings.spaces = true;
    CHECK(display_char(U' ', false, settings) == U'\u00b7');
    settings.spaces = false;
    set_show_all(settings, true);
    CHECK(display_char(U'\t', false, settings) == U'\u2192');
    CHECK(display_char(U' ', false, settings) == U'\u00b7');
    CHECK(display_char(U'a', false, settings) == U'a');
    CHECK(display_char(U' ', true, settings) == display_char(U' ', true));
    CHECK(encode_char(U'\u00b7', 437).has_value()); // Space symbol is available on DOS.
    const Document document({U"one\ttwo three", U"", U"last"});
    Layout layout;
    PageSetup page;
    page.columns = 7; // A short width forces wrapping around the space after the tab.
    page.form_lines = 14; // Default margins leave two body lines, forcing pagination too.
    layout.build(document, page);
    const auto original_lines = layout.lines();
    const size_t original_pages = layout.pages();
    for (const auto& line : original_lines) {
        const auto& paragraph = document[line.paragraph];
        for (size_t offset = line.start; offset < line.start + line.length; ++offset)
            CHECK(display_char(paragraph[offset], false, settings) != U'\0');
    }
    CHECK(layout.pages() == original_pages);
    CHECK(layout.lines().size() == original_lines.size());
    CHECK((layout.position_at(0, 4) == Position{0, 4}));
    CHECK(document[0] == U"one\ttwo three");
}

// Ruler coordinates are page coordinates, including inch labels after horizontal clipping.
TEST(view_ruler_scale) {
    const auto ruler = ruler_text(PageSetup{}.columns);
    CHECK(ruler.front() == U'[' && ruler.back() == U']');
    CHECK(ruler.size() == 66);
    CHECK(ruler[1] == U'.' && ruler[9] == U'.' && ruler[11] == U'.');
    CHECK(ruler[10] == U'1' && ruler[60] == U'6');
    CHECK(ruler.substr(25, 7) == U".....3.");
    CHECK(ruler_text(30).size() == 31);
    CHECK(ruler_text(30)[20] == U'2');
    CHECK(ruler_text(30)[30] == U']');
    CHECK(ruler_text(0) == U"[]");
}

// Every combination of furniture fits both requested sizes and leaves a contiguous text area.
TEST(view_geometry_combinations) {
    // Only furniture changes geometry; non-printing choices and line numbers do not.
    const std::vector<bool ViewSettings::*> furniture = {
        &ViewSettings::menu, &ViewSettings::ribbon, &ViewSettings::status_bar,
        &ViewSettings::ruler, &ViewSettings::window_borders, &ViewSettings::message_bar,
        &ViewSettings::horizontal_scroll, &ViewSettings::vertical_scroll,
    };
    constexpr int kScreenRows = 25; // Both required terminal sizes use 25 rows.
    for (const int columns : {80, 44}) {
        for (size_t mask = 0; mask < (size_t{1} << furniture.size()); ++mask) {
            ViewSettings settings;
            for (size_t choice = 0; choice < furniture.size(); ++choice)
                settings.*furniture[choice] = (mask & (size_t{1} << choice)) != 0;
            const auto view = ui::view_geometry(settings, kScreenRows, columns);
            CHECK(view.text_top >= 0 && view.text_left >= 0);
            CHECK(view.text_height >= 18 && view.text_width >= columns - 2);
            CHECK(view.text_top + view.text_height <= kScreenRows);
            CHECK(view.text_left + view.text_width <= columns);
            if (settings.ruler) CHECK(view.ruler_row == view.text_top - 1);
            if (settings.status_bar) CHECK(view.status_row >= view.text_top + view.text_height);
            if (settings.message_bar) CHECK(view.message_row == kScreenRows - 1);
            if (mask == 0) {
                CHECK(view.text_top == 0 && view.text_left == 0);
                CHECK(view.text_height == kScreenRows && view.text_width == columns);
            }
        }
        ViewSettings settings;
        const auto initial = ui::view_geometry(settings, kScreenRows, columns);
        CHECK(initial.text_top == 3 && initial.text_height == 19);
        settings.ribbon = false;
        CHECK(ui::view_geometry(settings, kScreenRows, columns).text_height == initial.text_height + 1);
        settings.window_borders = false;
        const auto scroll_only = ui::view_geometry(settings, kScreenRows, columns);
        CHECK(scroll_only.text_left == 0 && scroll_only.text_width == columns - 1);
        settings.horizontal_scroll = false;
        settings.vertical_scroll = false;
        const auto no_frame = ui::view_geometry(settings, kScreenRows, columns);
        CHECK(no_frame.text_width == columns && no_frame.text_height == scroll_only.text_height + 1);
    }
}

// Show All follows each individual choice and migrates old files on the next save.
TEST(show_all_is_derived) {
    ViewSettings view;
    set_show_all(view, true);
    CHECK(show_all(view) && view.tabs && view.paragraph_marks && view.spaces);
    view.tabs = false;
    CHECK(!show_all(view));
    view.tabs = true;
    view.spaces = false;
    CHECK(!show_all(view));
    set_show_all(view, false);
    CHECK(!view.tabs && !view.paragraph_marks && !view.spaces);
    const auto legacy = parse_settings("show_all = on\ntabs = off\nspaces = off\n");
    CHECK(show_all(legacy.view));
    CHECK(format_settings(legacy).find("show_all") == std::string::npos);
}

// Every starting scheme is complete, visible, and survives a settings round trip.
TEST(color_schemes_round_trip) {
    for (const auto scheme : {ColorScheme::Blue, ColorScheme::Black, ColorScheme::BlackAndWhite}) {
        SettingsFile settings;
        settings.palette = color_scheme(scheme);
        CHECK(!invisible_part(settings.palette));
        CHECK(parse_settings(format_settings(settings)).palette == settings.palette);
    }
    const auto blue = color_scheme(ColorScheme::Blue);
    CHECK((effective_color(blue, ColorPart::Ribbon) == PartColor{Color::Black, Color::Cyan}));
    CHECK((effective_color(blue, ColorPart::Ruler) == PartColor{Color::Blue, Color::White}));
    const auto black = color_scheme(ColorScheme::Black);
    CHECK(effective_color(black, ColorPart::Hidden).foreground != Color::Black);
    CHECK(color_scheme(ColorScheme::BlackAndWhite).monochrome);
}

// Each part accepts all sixteen colours; only decorations inherit the document background.
TEST(color_names_and_parts) {
    for (size_t part_index = 0; part_index < kColorPartCount; ++part_index) {
        const auto part = static_cast<ColorPart>(part_index);
        CHECK(!color_part_label(part).empty());
        for (int color_index = 0; color_index < kColorCount; ++color_index) {
            const auto foreground = static_cast<Color>(color_index);
            const auto background = foreground == Color::Blue ? Color::White : Color::Blue;
            std::string input = "color_scheme = blue\ncolor_text = " + std::string(background == Color::White ? "black" : "white") +
                                " on " + std::string(color_name(background)) + "\n";
            input += "color_" + std::string(color_part_name(part)) + " = " + std::string(color_name(foreground));
            if (!text_color_only(part)) input += " on " + std::string(color_name(background));
            const auto settings = parse_settings(input);
            CHECK(effective_color(settings.palette, part).foreground == foreground);
            CHECK(effective_color(settings.palette, part).background == background);
        }
    }
}

// Invalid or invisible choices are repaired, including inherited-background collisions.
TEST(color_invalid_and_invisible) {
    const auto defaults = color_scheme(ColorScheme::Blue);
    const auto invalid = parse_settings("color_ribbon = orange on cyan\ncolor_italic = yellow on red\n");
    CHECK(invalid.palette == color_scheme(ColorScheme::Platen));
    const auto invisible = parse_settings("color_ribbon = cyan on cyan\ncolor_italic = blue\n");
    CHECK(invisible.palette == color_scheme(ColorScheme::Platen));
    const auto black_background = parse_settings("color_text = white on black\ncolor_hidden = black\n");
    CHECK(!invisible_part(black_background.palette));
    auto palette = defaults;
    palette.parts[static_cast<size_t>(ColorPart::Ribbon)] = {Color::Cyan, Color::Cyan};
    CHECK(invisible_part(palette) == ColorPart::Ribbon);
    palette = defaults;
    palette.parts[static_cast<size_t>(ColorPart::Hidden)].foreground = Color::Blue;
    CHECK(invisible_part(palette) == ColorPart::Hidden);
    const auto unknown = parse_settings("color_future = amber\ncolor_ribbon = red on white\n");
    CHECK(format_settings(unknown).find("color_future = amber\n") != std::string::npos);
    CHECK(format_settings(unknown).find("color_ribbon = red on white\n") != std::string::npos);
}

// Scheme marks compare visible colours; resetting one part preserves the other edits.
TEST(color_scheme_matching_and_part_reset) {
    for (int scheme_index = 0; scheme_index < kColorSchemeCount; ++scheme_index) {
        const auto scheme = static_cast<ColorScheme>(scheme_index);
        auto palette = color_scheme(scheme);
        CHECK(matching_scheme(palette) == scheme_index);
        palette.parts[static_cast<size_t>(ColorPart::Italic)].background = Color::Red;
        CHECK(matching_scheme(palette) == scheme_index);
        palette.parts[static_cast<size_t>(ColorPart::Ribbon)].foreground = Color::Magenta;
        CHECK(matching_scheme(palette) == -1);
        const auto before_reset = palette;
        reset_color_part(palette, ColorPart::Ribbon, scheme);
        CHECK(matching_scheme(palette) == scheme_index);
        for (size_t part_index = 0; part_index < kColorPartCount; ++part_index) {
            if (part_index == static_cast<size_t>(ColorPart::Ribbon)) continue;
            CHECK(palette.parts[part_index] == before_reset.parts[part_index]);
        }
        palette.monochrome = !palette.monochrome;
        CHECK(matching_scheme(palette) == -1);
    }
}

// All saved colours survive both display reduction and a settings round trip.
TEST(sixteen_color_round_trip_and_display) {
    for (int foreground_index = 0; foreground_index < kColorCount; ++foreground_index) {
        for (int background_index = 0; background_index < kColorCount; ++background_index) {
            if (foreground_index == background_index) continue;
            const PartColor chosen{static_cast<Color>(foreground_index), static_cast<Color>(background_index)};
            SettingsFile settings;
            settings.palette.parts[static_cast<size_t>(ColorPart::Ribbon)] = chosen;
            const auto restored = parse_settings(format_settings(settings));
            CHECK(restored.palette.parts[static_cast<size_t>(ColorPart::Ribbon)] == chosen);
            CHECK(display_color(chosen, kColorCount) == chosen);
            const auto reduced = display_color(chosen, kBasicColorCount);
            CHECK(reduced.foreground != reduced.background);
            CHECK(static_cast<int>(reduced.foreground) < kBasicColorCount);
            CHECK(static_cast<int>(reduced.background) < kBasicColorCount);
        }
    }
    CHECK(display_color({Color::BrightRed, Color::Blue}, kBasicColorCount).foreground == Color::Red);
    CHECK(display_color({Color::BrightWhite, Color::White}, kBasicColorCount).foreground == Color::Black);
    // These spellings are the original file interface, including yellow and white.
    const std::array<std::string_view, kBasicColorCount> legacy_names = {
        "black", "red", "green", "yellow", "blue", "magenta", "cyan", "white"
    };
    for (int color_index = 0; color_index < kBasicColorCount; ++color_index)
        CHECK(color_name(static_cast<Color>(color_index)) == legacy_names[static_cast<size_t>(color_index)]);
}

// Optional colours follow document text until set; established kinds retain priority.
TEST(optional_formatting_colors) {
    for (int scheme_index = 0; scheme_index < kColorSchemeCount; ++scheme_index) {
        const auto scheme = static_cast<ColorScheme>(scheme_index);
        auto palette = color_scheme(scheme);
        const auto bold_default = palette.parts[static_cast<size_t>(ColorPart::Bold)].foreground;
        CHECK(formatting_part(palette, ColorPart::Text, true, false) ==
              (bold_default == Color::Inherit ? ColorPart::Text : ColorPart::Bold));
        // DOS uses colour for underline because colour text mode lacks that attribute.
        const auto underline_default = palette.parts[static_cast<size_t>(ColorPart::Underline)].foreground;
        CHECK(formatting_part(palette, ColorPart::Text, false, true) ==
              (underline_default == Color::Inherit ? ColorPart::Text : ColorPart::Underline));
        for (const auto optional : {ColorPart::Bold, ColorPart::Underline}) {
            // Always change the default, including DOS schemes already using bright cyan.
            const auto original = palette.parts[static_cast<size_t>(optional)].foreground;
            palette.parts[static_cast<size_t>(optional)].foreground =
                original == Color::BrightCyan ? Color::BrightGreen : Color::BrightCyan;
            CHECK(matching_scheme(palette) == -1);
            CHECK(formatting_part(palette, ColorPart::Text, optional == ColorPart::Bold,
                                  optional == ColorPart::Underline) == optional);
            for (const auto kind : {ColorPart::Italic, ColorPart::DoubleUnderline, ColorPart::Strike,
                                    ColorPart::CapitalsBaseline, ColorPart::Hidden, ColorPart::Combination})
                CHECK(formatting_part(palette, kind, true, true) == kind);
            SettingsFile settings;
            settings.palette = palette;
            CHECK(parse_settings(format_settings(settings)).palette == palette);
            reset_color_part(palette, optional, scheme);
            CHECK(matching_scheme(palette) == scheme_index);
        }
    }
    const auto inherited = parse_settings("color_bold = same as document text\n"
                                          "color_underline = same as document text\n");
    // Settings that equal the old default scheme move to the new one. On DOS that scheme
    // colours underlined text, so these lines are a choice there and stay as they are.
    const bool old_default = color_scheme(ColorScheme::Blue).parts[static_cast<size_t>(ColorPart::Underline)].foreground == Color::Inherit;
    auto explicit_inheritance = color_scheme(old_default ? ColorScheme::Platen : ColorScheme::Blue);
    explicit_inheritance.parts[static_cast<size_t>(ColorPart::Bold)].foreground = Color::Inherit;
    explicit_inheritance.parts[static_cast<size_t>(ColorPart::Underline)].foreground = Color::Inherit;
    CHECK(inherited.palette == explicit_inheritance);
    auto palette = inherited.palette;
    palette.parts[static_cast<size_t>(ColorPart::Text)].foreground = Color::BrightGreen;
    CHECK(effective_color(palette, ColorPart::Bold).foreground == Color::BrightGreen);
    CHECK(effective_color(palette, ColorPart::Underline).foreground == Color::BrightGreen);
    palette.parts[static_cast<size_t>(ColorPart::Bold)].foreground = Color::BrightWhite;
    palette.parts[static_cast<size_t>(ColorPart::Underline)].foreground = Color::BrightCyan;
    CHECK(formatting_part(palette, ColorPart::Text, true, true) == ColorPart::Bold);
}

// Shortcut choices survive settings files and keep the actual item's background.
TEST(shortcut_colors_and_legacy_settings) {
    for (int scheme_index = 0; scheme_index < kColorSchemeCount; ++scheme_index) {
        SettingsFile settings;
        settings.palette = color_scheme(static_cast<ColorScheme>(scheme_index));
        if (scheme_index < 4) CHECK(settings.palette.parts[static_cast<size_t>(ColorPart::HighlightedLetter)].foreground ==
              Color::BrightYellow);
        CHECK(parse_settings(format_settings(settings)).palette == settings.palette);
    }
    const auto legacy = parse_settings("color_menu_letter = green on white\ncolor_ribbon = red on cyan\n");
    CHECK((effective_color(legacy.palette, ColorPart::MenuLetter) == PartColor{Color::Green, Color::White}));
    CHECK((effective_color(legacy.palette, ColorPart::Ribbon) == PartColor{Color::Red, Color::Cyan}));
    CHECK(color_part_name(ColorPart::HighlightedLetter) == "highlighted_letter");
    CHECK(color_part_label(ColorPart::HighlightedLetter) == "Highlighted letter");
    for (const int available : {kBasicColorCount, kColorCount}) {
        for (int background_index = 0; background_index < available; ++background_index) {
            const auto background = static_cast<Color>(background_index);
            const auto foreground = background == Color::Black ? Color::White : Color::Black;
            const PartColor surface{foreground, background};
            CHECK(shortcut_color(surface, background, available) == surface);
            CHECK(shortcut_color(surface, Color::BrightYellow, available).background == background);
        }
    }
    // Bright colours can collide only after reduction on an eight-colour terminal.
    CHECK((shortcut_color({Color::White, Color::Yellow}, Color::BrightYellow, kBasicColorCount) ==
           PartColor{Color::White, Color::Yellow}));
}

// Letters follow the named columns, with bright choices unavailable on eight-colour screens.
TEST(color_letters_and_contrast) {
    for (int position = 0; position < kColorCount; ++position) {
        const auto expected = color_grid_entry(position % kBasicColorCount, position / kBasicColorCount);
        CHECK(color_from_letter(static_cast<char>('a' + position), kColorCount) == expected);
        CHECK(color_from_letter(static_cast<char>('A' + position), kColorCount) == expected);
        CHECK(color_from_letter(static_cast<char>('a' + position), kBasicColorCount).has_value() ==
              (position < kBasicColorCount));
    }
    CHECK(!color_from_letter('s', kColorCount));
    CHECK(!color_from_letter('@', kColorCount));
    CHECK(!hard_to_read({Color::White, Color::Black}));
    CHECK(hard_to_read({Color::Black, Color::Black}));
    CHECK(hard_to_read({Color::Green, Color::Blue}));
    CHECK(hard_to_read({Color::Blue, Color::Green}));
    CHECK(!hard_to_read({Color::BrightGreen, Color::Blue}));
    // Yellow is judged as the light yellow of most terminals, not VGA's brown.
    CHECK(!hard_to_read({Color::Yellow, Color::Blue}));
    CHECK(hard_to_read({Color::DarkGrey, Color::Blue}));
    const auto blue = color_scheme(ColorScheme::Blue);
    CHECK(effective_color(blue, ColorPart::DoubleUnderline).foreground == Color::BrightGreen);
    CHECK(effective_color(blue, ColorPart::SectionBreak).foreground == Color::BrightGreen);
    const auto saved = parse_settings("color_double_underline = green\ncolor_section_break = green\n");
    CHECK(effective_color(saved.palette, ColorPart::SectionBreak).foreground == Color::Green);
}

// Modal policy protects text and lists while allowing Alt shortcuts everywhere.
TEST(font_sizes_can_be_listed_and_typed) {
    CHECK(size_choices(24).size() == 14);
    // A size in between keeps its place in the list.
    const auto odd = size_choices(21);
    CHECK(odd.size() == 15 && std::is_sorted(odd.begin(), odd.end()));
    CHECK(std::count(odd.begin(), odd.end(), 21) == 1);
    CHECK(size_choices(1).front() == 1 && size_choices(255).back() == 255);
    CHECK(half_points_from("14") == 28 && half_points_from("10.5") == 21 && half_points_from("12.") == 24);
    CHECK(half_points_from("12.0") == 24 && half_points_from(".5") == 1 && half_points_from("127.5") == 255);
    for (const char* wrong : {"", ".", "0", "128", "1000", "10.3", "1.55", "-4", "ab", "1.2.5"})
        CHECK(!half_points_from(wrong));
    // Every size Word can store can be typed the way it is shown.
    for (int half_points = 1; half_points <= 255; ++half_points) {
        const auto shown = points_label(half_points);
        CHECK(half_points_from(shown.substr(0, shown.find(' '))) == half_points);
    }
}

TEST(dialog_keyboard_policy) {
    using namespace ep::ui;
    CHECK(dialog_action({DialogKey::Enter}, false, false) == DialogAction::Accept);
    CHECK(dialog_action({DialogKey::Enter}, false, true) == DialogAction::Accept);
    CHECK(dialog_action({DialogKey::Escape}, false, true) == DialogAction::Cancel);
    CHECK(dialog_action({DialogKey::Space}, false, true) == DialogAction::Accept);
    CHECK(dialog_action({DialogKey::Space}, true, false) == DialogAction::Control);
    CHECK(dialog_action({DialogKey::Letter, L'n', true}, true, false) == DialogAction::Shortcut);
    CHECK(dialog_action({DialogKey::Letter, L'z', true}, true, false) == DialogAction::Shortcut);
    CHECK(dialog_action({DialogKey::Letter, L'n'}, true, false) == DialogAction::Control);
    CHECK(dialog_action({DialogKey::Letter, L'n'}, false, false) == DialogAction::Shortcut);
    CHECK(dialog_action({DialogKey::Letter, L'a'}, false, false, true) == DialogAction::Control);
    CHECK(dialog_action({DialogKey::Letter, L'A'}, false, false, true) == DialogAction::Control);
    CHECK(dialog_action({DialogKey::Letter, L's'}, false, false, true) == DialogAction::Control);
    CHECK(dialog_action({DialogKey::Letter, L'a', true}, false, false, true) == DialogAction::Shortcut);
    CHECK(dialog_action({DialogKey::Letter, L'r'}, false, false, true) == DialogAction::Shortcut);
    const std::vector<std::string> names = {"alpha", "beta", "ALPINE"};
    CHECK(next_initial(names, 0, 'a') == 2);
    CHECK(next_initial(names, 2, 'a') == 0);
    CHECK(next_initial(names, 1, 'z') == 1);
    CHECK(next_initial({}, 0, 'a') == 0);
    CHECK(effective_color(color_scheme(ColorScheme::Blue), ColorPart::Combination).foreground == Color::BrightMagenta);
    CHECK(effective_color(parse_settings("color_combination = magenta\n").palette,
                          ColorPart::Combination).foreground == Color::Magenta);
}

// Character and printer rows always receive distinct, visible shortcut letters.
TEST(dialog_choice_letters) {
    const auto labels = ep::ui::choice_labels({"Bold", "Italic", "Underline", "Double underline",
        "Strikethrough", "Small capitals", "All capitals", "Hidden", "Position", "Font", "Size"});
    std::string used;
    for (const auto& label : labels) {
        const auto marker = label.find('&');
        CHECK(marker != std::string::npos);
        if (marker == std::string::npos) continue;
        const char letter = static_cast<char>(std::tolower(static_cast<unsigned char>(label[marker + 1])));
        CHECK(used.find(letter) == std::string::npos);
        used += letter;
    }
    CHECK(ep::ui::choice_labels({"Printer"})[0] == "&Printer");
}

// Browser rules remain independent of curses and preserve arbitrary user endings.
TEST(file_browser_names) {
    using namespace ep;
    std::vector<std::string> names = {"zebra", "Beta", "alpha", "ALPHA"};
    sort_file_names(names);
    CHECK(names == std::vector<std::string>({"ALPHA", "alpha", "Beta", "zebra"}));
    for (const auto& ending : {".doc", ".DOC", ".txt", ".TXT", ".bin", ""}) {
        const std::string name = std::string("letter") + ending;
        const bool word = folded_name(ending) == ".doc";
        const bool text = folded_name(ending) == ".txt";
        CHECK(matches_file_filter(name, FileFilter::Documents) == (word || text));
        CHECK(matches_file_filter(name, FileFilter::Word) == word);
        CHECK(matches_file_filter(name, FileFilter::Text) == text);
        CHECK(matches_file_filter(name, FileFilter::All));
    }
    CHECK(change_file_ending("letter.DOC", false) == "letter.TXT");
    CHECK(change_file_ending("letter.txt", true) == "letter.DOC");
    CHECK(change_file_ending("letter.bin", true, true) == "letter.bin");
    CHECK(change_file_ending("letter", true) == "letter");
    CHECK(change_file_ending("letter", true, true) == "letter.DOC");
    CHECK(change_file_ending("letter", false, true) == "letter.TXT");
    const auto existing = std::filesystem::absolute("existing");
    CHECK(accepted_file_path(existing, true, existing) == existing);
    CHECK(accepted_file_path(existing, true, {}) == existing.string() + ".DOC");
    // DOS paths, wherever the tests run: "C:/" is a drive's top folder.
    CHECK(full_path("C:/LETTERS/MAY.DOC", true) == "C:/LETTERS/MAY.DOC");
    CHECK(containing_folder("C:/MAY.DOC", true) == "C:/");
    CHECK(containing_folder("C:/LETTERS/MAY.DOC", true) == "C:/LETTERS");
    CHECK(is_top_folder("C:/", true) && !is_top_folder("C:/LETTERS", true));
    CHECK(is_top_folder("/", false) && !is_top_folder("/letters", false));
    CHECK(accepted_file_path("letter.txt", true, {}) == "letter.txt");
    const auto parent = parent_folder(std::filesystem::path("/letters/drafts/../archive"));
    CHECK(parent.first == std::filesystem::path("/letters"));
    CHECK(parent.second == "archive");
    CHECK(parent_folder("/letters/archive/") == parent);
    CHECK(folder_selection({"..", "alpha", "archive", "drafts"}, parent.second) == 2);
    CHECK(folder_selection({"..", "alpha"}, "gone") == 0);
}

// Discovery must return paths without requiring their destinations to be readable.
TEST(file_browser_places) {
    const auto places = ep::ui::file_places();
    CHECK(!places.empty());
    for (const auto& place : places) {
        CHECK(!place.label.empty());
        CHECK(!place.path.empty());
    }
    // There is deliberately no exists/status call here: destinations may be offline.
    const auto missing = ep::read_folder("/electric-platen-missing-folder", ep::FileFilter::All);
    CHECK(static_cast<bool>(missing.error));
}

// A dangling link still appears as a place, proving discovery does not require a target.
TEST(file_browser_inaccessible_place) {
    const auto container = std::filesystem::temp_directory_path() / "ep-place-discovery";
    std::filesystem::create_directories(container);
    const auto link = container / "offline";
    std::error_code link_error;
    std::filesystem::create_directory_symlink(container / "missing", link, link_error);
    // Windows may deny symlink creation; keep the portable container check there.
    if (!link_error) {
        std::vector<ep::ui::FilePlace> places;
        ep::ui::append_place_entries(places, container);
        CHECK(places.size() == 1);
        CHECK(places.front().path == link);
        std::filesystem::remove(link);
    }
    std::filesystem::remove(container);
}

// History preserves every paragraph byte, not just the visible text.
static std::vector<ParagraphData> editing_snapshot(const Document& document) {
    std::vector<ParagraphData> result;
    for (size_t paragraph = 0; paragraph < document.size(); ++paragraph)
        result.push_back(document.paragraph_data(paragraph));
    return result;
}

// Exercise compound edits, selection restoration, redo and branching.
TEST(editing_history_and_clipboard) {
    Editor editor;
    editor.type(U"first"); editor.enter(); editor.type(U"second");
    editor.select_all();
    editor.toggle_character(CharacterField::Bold);
    const auto original = editing_snapshot(editor.document());
    editor.copy(); editor.cut();
    CHECK(editor.document().end() == Position{});
    editor.paste();
    CHECK(editing_snapshot(editor.document()) == original);
    editor.undo(); editor.undo();
    CHECK(editor.has_selection());
    CHECK(editing_snapshot(editor.document()) == original);
    while (editor.can_undo()) editor.undo();
    CHECK(editor.document().end() == Position{});
    CHECK(!editor.modified());
    while (editor.can_redo()) editor.redo();
    CHECK(editing_snapshot(editor.document()) == original);
    editor.clear(); editor.paste();
    CHECK(editing_snapshot(editor.document()) == original);
    editor.backspace(); editor.backspace(); editor.undo();
    CHECK(editing_snapshot(editor.document()) == original);
    editor.page_break(); editor.undo();
    CHECK(editing_snapshot(editor.document()) == original);
    editor.redo(); editor.undo(); editor.type(U"branch");
    CHECK(!editor.can_redo());
    // However small the limit, the last change can still be undone, and only that one.
    editor.history_limit(1);
    CHECK(editor.can_undo());
    editor.undo();
    CHECK(!editor.can_undo());
}

// Deleting a long document must be undoable: the newest step is never dropped for its size.
TEST(editing_undo_large_deletion) {
    Editor editor;
    const std::u32string long_text(200000, U'a');
    editor.type(long_text);
    editor.select_all();
    editor.delete_char();
    editor.undo();
    CHECK(editor.document()[0] == long_text);
}

// Find and replace use original match positions, including accented CP437 pairs.
TEST(editing_search_replace) {
    Editor editor;
    editor.type(U"Élan cat scatter CAT"); editor.enter(); editor.type(U"cat");
    editor.search.text = U"élan";
    bool wrapped = false;
    CHECK(editor.find_next(wrapped)); CHECK(wrapped);
    CHECK(editor.selected_text() == U"Élan");
    editor.search.text = U"cat"; editor.search.whole_word = true;
    CHECK(editor.find_next(wrapped)); CHECK(editor.selected_text() == U"cat");
    editor.search.up = true;
    CHECK(editor.find_next(wrapped)); CHECK(wrapped); CHECK(editor.cursor().paragraph == 1);
    editor.search.replacement = U"catcat";
    const auto before = editing_snapshot(editor.document());
    CHECK(editor.replace_all() == 3);
    editor.undo(); CHECK(editing_snapshot(editor.document()) == before);
    editor.redo(); CHECK(editor.document()[1] == U"catcat");
    editor.search.text.clear(); CHECK(editor.replace_all() == 0);
}

// The quick search must choose exactly what trying every place in turn would choose.
TEST(editing_search_matches_plain_search) {
    std::mt19937 random(20261224);
    const std::u32string letters = U"aAbB éÉ";
    const auto any = [&](size_t limit) { return static_cast<size_t>(random() % limit); };
    for (int round = 0; round < 1500; ++round) {
        Editor editor;
        for (size_t left = any(40); left > 0; --left) {
            const size_t choice = any(letters.size() + 1);
            if (choice == letters.size()) editor.enter(); else editor.type(letters[choice]);
        }
        for (size_t left = any(45); left > 0; --left) editor.left();
        editor.search.text.clear();
        for (size_t left = 1 + any(3); left > 0; --left) editor.search.text += letters[any(letters.size())];
        editor.search.match_case = any(2); editor.search.up = any(2);
        const auto lower = [](char32_t letter) { return letter == U'É' ? U'é' : letter == U'A' || letter == U'B' ? letter + 32 : letter; };
        std::vector<Position> places;
        for (size_t paragraph = 0; paragraph < editor.document().size(); ++paragraph)
            for (size_t offset = 0; offset + editor.search.text.size() <= editor.document()[paragraph].size(); ++offset) {
                bool same = true;
                for (size_t index = 0; index < editor.search.text.size(); ++index) {
                    const char32_t found = editor.document()[paragraph][offset + index], wanted = editor.search.text[index];
                    same = same && (editor.search.match_case ? found == wanted : lower(found) == lower(wanted));
                }
                if (same) places.push_back({paragraph, offset});
            }
        const Position start = editor.cursor();
        bool wrapped = false;
        const bool found = editor.find_next(wrapped);
        CHECK(found == !places.empty());
        if (places.empty()) { CHECK(editor.cursor() == start && !wrapped); continue; }
        Position expected = editor.search.up ? places.back() : places.front();
        bool expected_wrap = true;
        for (const auto& place : places) {
            if (editor.search.up && place < start) { expected = place; expected_wrap = false; }
            if (!editor.search.up && !(place < start)) { expected = place; expected_wrap = false; break; }
        }
        CHECK(wrapped == expected_wrap);
        CHECK(editor.cursor() == Position(expected.paragraph, expected.offset + editor.search.text.size()));
    }
}

// A fixed generator makes a few hundred varied edits reproducible and cheap.
TEST(editing_random_history) {
    Editor editor;
    editor.type(U"original"); editor.enter(); editor.type(U"document");
    const auto original = editing_snapshot(editor.document());
    size_t baseline = 0;
    while (editor.can_undo()) { editor.undo(); ++baseline; }
    while (editor.can_redo()) editor.redo();
    unsigned random_state = 1977;
    for (size_t edit = 0; edit < 350; ++edit) {
        random_state = random_state * 1664525U + 1013904223U;
        switch ((random_state >> 16) % 8) {
            case 0: editor.left(); break;
            case 1: editor.right(); break;
            case 2: editor.enter(); break;
            case 3: editor.backspace(); break;
            case 4: editor.delete_char(); break;
            case 5: editor.page_break(); break;
            case 6: editor.toggle_character(CharacterField::Italic); break;
            default: editor.type(U"text"); break;
        }
    }
    const auto final = editing_snapshot(editor.document());
    size_t steps = 0;
    while (editor.can_undo()) { editor.undo(); ++steps; }
    CHECK(editor.document().end() == Position{});
    for (size_t step = 0; step < baseline; ++step) editor.redo();
    CHECK(editing_snapshot(editor.document()) == original);
    while (editor.can_redo()) editor.redo();
    CHECK(editing_snapshot(editor.document()) == final);
    CHECK(steps > baseline);
}

// Saving retains history and anchors the modified mark to a particular state.
TEST(editing_saved_state_and_grouping) {
    Editor editor;
    editor.type(U'a'); editor.type(U'b'); editor.type(U' ');
    editor.type(U'c'); editor.type(U'd'); editor.undo();
    CHECK(editor.document()[0] == U"ab ");
    editor.undo(); CHECK(!editor.modified()); editor.redo();
    const auto path = (std::filesystem::temp_directory_path() / "ep-history-save.doc").string();
    editor.save(path, Editor::FileFormat::Word);
    editor.redo(); CHECK(editor.modified());
    editor.undo(); CHECK(!editor.modified());
    editor.type(U'e'); CHECK(editor.modified()); CHECK(!editor.can_redo());
    editor.undo(); CHECK(!editor.modified());
    std::filesystem::remove(path);
}

// Verify deletion, replacement and formatting restore all original bytes.
TEST(editing_individual_steps) {
    Editor editor;
    editor.type(U"one"); editor.enter(); editor.type(U"two");
    editor.select_all(); editor.toggle_character(CharacterField::Italic);
    const auto original = editing_snapshot(editor.document());
    editor.type(U"replacement"); editor.undo();
    CHECK(editing_snapshot(editor.document()) == original); CHECK(editor.has_selection());
    editor.delete_char(); editor.undo(); CHECK(editing_snapshot(editor.document()) == original);
    editor.select(false); editor.doc_start(); editor.delete_char(); editor.delete_char();
    editor.undo(); CHECK(editing_snapshot(editor.document()) == original);
    editor.search.text = U"one"; editor.search.replacement = U"new";
    bool wrapped = false;
    editor.find_next(wrapped); CHECK(editor.replace());
    editor.undo(); CHECK(editing_snapshot(editor.document()) == original);
    editor.redo(); CHECK(editor.document()[0] == U"new");
}

// Word sample replacement and undo preserve the original writer output exactly.
TEST(editing_word_replace_undo) {
    const auto source = std::filesystem::path(EP_SAMPLES) / "LETTER.DOC";
    if (!std::filesystem::exists(source)) { skipped = true; return; }
    const auto scratch = std::filesystem::temp_directory_path() / "ep-editing-letter.doc";
    std::filesystem::copy_file(source, scratch, std::filesystem::copy_options::overwrite_existing);
    Editor editor; editor.load(scratch.string());
    const auto original = editing_snapshot(editor.document());
    size_t lost = 0;
    WordInfo info; parse_word(read_file(scratch.string()), info);
    const auto before = format_word(editor.document(), info, lost);
    editor.search.text = U"the"; editor.search.replacement = U"the replacement";
    CHECK(editor.replace_all() > 0); editor.undo();
    CHECK(editing_snapshot(editor.document()) == original);
    editor.save(scratch.string(), Editor::FileFormat::Word);
    CHECK(read_file(scratch.string()) == before);
    std::filesystem::remove(scratch);
}

// Replacement must take each match's own first format, even when matches differ.
TEST(editing_replace_all_mixed_formats) {
    Editor editor;
    editor.type(U"cat "); editor.toggle_character(CharacterField::Bold); editor.type(U"cat");
    editor.search.text = U"cat"; editor.search.replacement = U"kitten";
    CHECK(editor.replace_all() == 2);
    CHECK(!character_value(editor.document().char_format(0, 0), CharacterField::Bold));
    CHECK(character_value(editor.document().char_format(0, 7), CharacterField::Bold));
}

// Header values must survive after the source buffer is destroyed, with no raw header retained.
TEST(word_header_values_are_rebuilt) {
    WordInfo original_info;
    original_info.style_sheet_name = "EXAMPLE.STY";
    original_info.printer_name = "PRINTER8";
    original_info.code_page = 850;
    original_info.was_formatted = true;
    original_info.mark_revisions = true;
    original_info.revision_text = 6; // MS 1989 revTextDline: double underline insertions.
    original_info.revision_bar = 2;
    original_info.widow_control = true;
    original_info.print_hidden = true;
    original_info.print_outline = true;
    original_info.printer_checksum = 0x1234;
    original_info.default_tab_width = 720; // Half an inch, expressed in twips.
    original_info.style_checksum = 0x5678;
    size_t lost_count = 0; // Number of characters outside the selected code page.
    std::string source = format_word(Document({std::u32string(U"example")}), original_info, lost_count);
    WordInfo decoded_info;
    const Document document = parse_word(source, decoded_info);
    source.assign(source.size(), 'X'); // The writer cannot consult the source buffer.
    CHECK(decoded_info.style_sheet_name == original_info.style_sheet_name);
    CHECK(decoded_info.printer_name == original_info.printer_name);
    CHECK(decoded_info.code_page == original_info.code_page);
    CHECK(decoded_info.was_formatted == original_info.was_formatted);
    CHECK(decoded_info.mark_revisions == original_info.mark_revisions);
    CHECK(decoded_info.revision_text == original_info.revision_text);
    CHECK(decoded_info.revision_bar == original_info.revision_bar);
    CHECK(decoded_info.widow_control == original_info.widow_control);
    CHECK(decoded_info.print_hidden == original_info.print_hidden);
    CHECK(decoded_info.print_outline == original_info.print_outline);
    CHECK(decoded_info.printer_checksum == original_info.printer_checksum);
    CHECK(decoded_info.default_tab_width == original_info.default_tab_width);
    CHECK(decoded_info.style_checksum == original_info.style_checksum);
    CHECK(format_word(document, decoded_info, lost_count) ==
          format_word(document, original_info, lost_count));
}

// Word 5.5 trusts the paragraph heights in a file of its own version, so none may be left to chance.
TEST(word_paragraph_heights_are_stored_as_unknown) {
    std::vector<ParagraphData> paragraphs;
    for (int count = 0; count < 60; ++count) {
        ParagraphData paragraph;
        paragraph.text = U"text";
        paragraph.char_formats.assign(4, FormatBytes());
        for (int before = 0; before <= count % 7; ++before)
            paragraph.para_format = paragraph_change(FormatBytes(), ParagraphField::Before, before * 20 + 20);
        paragraphs.push_back(paragraph);
    }
    size_t lost_count = 0;
    const std::string saved = format_word(Document(paragraphs), WordInfo(), lost_count);
    const auto word = [&](size_t at) { return static_cast<unsigned char>(saved[at]) | static_cast<unsigned char>(saved[at + 1]) << 8; };
    size_t runs_seen = 0;
    for (int page = word(0x12); page < word(0x14); ++page) {
        const size_t at = static_cast<size_t>(page) * 128, runs = static_cast<unsigned char>(saved[at + 127]);
        const size_t heights = at + 4 + runs * 6;
        CHECK(saved.substr(heights, runs * 6) == std::string(runs * 6, '\0'));
        for (size_t run = 0; run < runs; ++run) {
            const size_t format = static_cast<size_t>(word(at + 4 + run * 6 + 4));
            CHECK(format == 0xFFFF || at + 4 + format >= heights + runs * 6);   // Formats start after the heights.
        }
        runs_seen += runs;
    }
    CHECK(runs_seen >= 60);
    WordInfo info;
    const Document reopened = parse_word(saved, info);
    CHECK(info.not_understood.empty() && reopened.size() == paragraphs.size());
    for (size_t paragraph = 0; paragraph < paragraphs.size(); ++paragraph)
        CHECK(reopened.para_format(paragraph) == paragraphs[paragraph].para_format);
}

// MS 1989 requires zero DOP defaults and absent pagination caches for an OEM writer.
TEST(word_new_header_defaults_and_absent_caches) {
    size_t lost_count = 0; // Number of unencodable text characters.
    const std::string saved = format_word(Document(), WordInfo(), lost_count);
    for (size_t byte_offset = 108; byte_offset < 116; ++byte_offset) {
        CHECK(saved[byte_offset] == 0); // The eight-byte DOP defaults to all zeros.
    }
    CHECK(saved[116] == 7); // Word 5.5, which expects paragraph heights (checked below).
    CHECK(saved[117] == 0); // New documents have no prior autosave formatting state.
    CHECK(saved[118] == 0 && saved[119] == 0); // pnPgtb: no page table.
    CHECK(saved[124] == 0 && saved[125] == 0); // pnRhtb: no running head table.
    CHECK(saved[120] == saved[22] && saved[121] == saved[23]); // pnMacBkmk equals pnBkmk.
    WordInfo decoded_info;
    parse_word(saved, decoded_info);
    CHECK(decoded_info.style_sheet_name.empty());
    CHECK(decoded_info.printer_name.empty());
    CHECK(decoded_info.code_page == 437);
}

// Compare summary values without comparing the derived text-length cache.
void check_summary(const WordInfo& before, const WordInfo& after) {
    CHECK(before.has_summary == after.has_summary);
    CHECK(before.title == after.title);
    CHECK(before.author == after.author);
    CHECK(before.operator_name == after.operator_name);
    CHECK(before.keywords == after.keywords);
    CHECK(before.comments == after.comments);
    CHECK(before.summary_version == after.summary_version);
    CHECK(before.revision_date == after.revision_date);
    CHECK(before.creation_date == after.creation_date);
    CHECK(before.revision_century == after.revision_century);
    CHECK(before.creation_century == after.creation_century);
}

// Compare section meanings even when a clipboard remaps marker indices.
void check_sections(const Document& before, const Document& after) {
    CHECK(before.has_section_table == after.has_section_table);
    CHECK(before.final_section == after.final_section);
    const auto original_positions = section_positions(before);
    const auto saved_positions = section_positions(after);
    CHECK(original_positions == saved_positions);
    if (original_positions != saved_positions) return;
    for (const auto& position : original_positions)
        CHECK(before.section_format(before[position.paragraph][position.offset]) ==
              after.section_format(after[position.paragraph][position.offset]));
}

// Exercise every summary field and both forms of real section descriptor without external files.
TEST(word_summary_and_default_sections) {
    WordInfo info;
    info.has_summary = true;
    info.title = "Title";
    info.author = "Author";
    info.operator_name = "Operator";
    info.keywords = "Keywords";
    info.comments = "Comments";
    info.summary_version = "Version";
    info.revision_date = "12/23/26";
    info.creation_date = "12/22/26";
    info.revision_century = 1;
    info.creation_century = 1;
    Document document(std::vector<std::u32string>{U"before", U"after"});
    document.has_section_table = true;
    SectionProperties properties;
    properties.styled = true;
    properties.style = 110;
    properties.break_kind = 3;
    properties.page_number_format = 4;
    properties.line_restart = 2;
    properties.page_height = 16000;
    properties.page_width = 12000;
    properties.first_page_number = 7;
    properties.top_margin = 1000;
    properties.text_height = 13000;
    properties.left_margin = 1700;
    properties.column_width = 4000;
    properties.running_head_code = 0;
    properties.mirror_margins = true;
    properties.line_numbers = true;
    properties.auto_page_number = true;
    properties.end_footnotes = true;
    properties.header_top = 500;
    properties.footer_top = 15000;
    properties.column_spacing = 600;
    properties.gutter = 300;
    properties.page_number_top = 14000;
    properties.page_number_left = 8000;
    properties.line_number_distance = 400;
    properties.columns = 4;
    properties.header_overlap = true;
    properties.footer_overlap = true;
    properties.page_number_bottom = true;
    properties.page_number_alignment = 3;
    properties.line_number_increment = 5;
    document.insert({0, 6}, std::u32string(1, document.import_section(properties)));
    size_t lost = 0;
    WordInfo reopened_info;
    const auto saved = format_word(document, info, lost);
    const auto reopened = parse_word(saved, reopened_info);
    check_summary(info, reopened_info);
    check_sections(document, reopened);
    CHECK(reopened_info.summary_text_length == text_end_of(saved) - 128);
    CHECK(reopened_info.not_understood.empty());
    CHECK(reopened.section_after({0, 6}).columns == 1);
    // Summary edits are saved from the new values rather than the opened summary bytes.
    reopened_info.title = "Changed title";
    reopened_info.comments = "Changed comments";
    reopened_info.revision_date = "12/24/26";
    reopened_info.creation_century = 2;
    Document edited = reopened;
    edited.insert({0, 0}, U"more ");
    WordInfo edited_info;
    const auto edited_bytes = format_word(edited, reopened_info, lost);
    parse_word(edited_bytes, edited_info);
    check_summary(reopened_info, edited_info);
    CHECK(edited_info.summary_text_length == text_end_of(edited_bytes) - 128);
    Document ordinary(std::vector<std::u32string>{U"plain"});
    const auto plain = parse_word(format_word(ordinary, WordInfo{}, lost), reopened_info);
    CHECK(!plain.has_section_table);
    CHECK(!reopened_info.has_summary);
}

// All sixteen private fixtures stay optional and are never embedded in tracked files.
TEST(word_stage2_all_sixteen_samples) {
    const std::filesystem::path sample_root = std::filesystem::path(EP_SAMPLES).parent_path();
    const std::vector<std::string> names = {"word55/CHARTEST", "word55/LETTER", "word55/MEMO", "word55/NEWS",
        "word55/OCTOBER", "word55/REPORT", "word55/TYPOS", "word55/WINNERS", "BOOK", "CAPS", "CLAUDE",
        "DELETE", "MARGIN", "NUM", "SECT1", "SECT5"};
    for (const auto& name : names) {
        const auto path = sample_root / (name + ".DOC");
        if (!std::filesystem::exists(path)) {
            std::printf("  SKIP missing stage-two fixture %s\n", name.c_str());
            skipped = true;
            continue;
        }
        WordInfo info;
        const auto original = parse_word(read_file(path.string()), info);
        size_t lost = 0;
        WordInfo reopened_info;
        const auto reopened = parse_word(format_word(original, info, lost), reopened_info);
        check_summary(info, reopened_info);
        check_sections(original, reopened);
        CHECK(lost == 0);
        Editor editor;
        editor.load(path.string());
        editor.doc_start();
        // Save each intermediate edit, then undo restores the complete original metadata.
        const auto check_edited_save = [&]() {
            WordInfo saved_info;
            const auto bytes = format_word(editor.document(), info, lost);
            const auto saved_document = parse_word(bytes, saved_info);
            check_sections(editor.document(), saved_document);
            check_summary(info, saved_info);
            CHECK(saved_info.summary_text_length == text_end_of(bytes) - 128);
        };
        editor.type(U"edited ");
        check_edited_save();
        editor.enter();
        check_edited_save();
        editor.delete_char();
        check_edited_save();
        while (editor.can_undo()) editor.undo();
        check_sections(original, editor.document());
        CHECK(same(original, editor.document()));
        while (editor.can_redo()) editor.redo();
        while (editor.can_undo()) editor.undo();
        check_sections(original, editor.document());
    }
}

// A fixed seed exercises section markers through editing, clipboard, replacement and history.
TEST(word_sections_random_edits_and_clipboard) {
    const auto path = std::filesystem::temp_directory_path() / "ep-stage2-sections.doc";
    write_file(path.string(), section_test_file());
    Editor editor;
    editor.load(path.string());
    const auto original = editor.document();
    unsigned random_state = 1989; // Reproducible edit sequence.
    WordInfo info;
    parse_word(section_test_file(), info);
    size_t lost = 0;
    for (size_t edit = 0; edit < 350; ++edit) {
        random_state = random_state * 1664525U + 1013904223U;
        switch ((random_state >> 16) % 12) {
            case 0: editor.left(); break;
            case 1: editor.right(); break;
            case 2: editor.enter(); break;
            case 3: editor.backspace(); break;
            case 4: editor.delete_char(); break;
            case 5: editor.type(U"text"); break;
            case 6: editor.doc_start(); editor.select(true); editor.right(); editor.copy(); break;
            case 7: editor.paste(); break;
            case 8: editor.cut(); break;
            case 9: editor.doc_end(); break;
            case 10:
                editor.search.text = U"text";
                editor.search.replacement = U"replacement";
                editor.replace_all();
                break;
            default: editor.select(false); break;
        }
        if (edit % 17 == 0) {
            WordInfo reopened_info;
            const auto saved = format_word(editor.document(), info, lost);
            const auto reopened = parse_word(saved, reopened_info);
            // Word splits mid-paragraph breaks into paragraphs; compare the semantic section sequence.
            const auto positions = section_positions(editor.document());
            const auto reopened_positions = section_positions(reopened);
            CHECK(positions.size() == reopened_positions.size());
            if (positions.size() == reopened_positions.size()) {
                for (size_t index = 0; index < positions.size(); ++index) {
                    const auto before = positions[index];
                    const auto after = reopened_positions[index];
                    CHECK(editor.document().section_format(editor.document()[before.paragraph][before.offset]) ==
                          reopened.section_format(reopened[after.paragraph][after.offset]));
                }
            }
        }
    }
    while (editor.can_undo()) editor.undo();
    CHECK(same(original, editor.document()));
    check_sections(original, editor.document());
    while (editor.can_redo()) editor.redo();
    while (editor.can_undo()) editor.undo();
    check_sections(original, editor.document());
    // Copy a section break to a new document: its SEP travels with the clipboard.
    editor.doc_start();
    editor.right();
    editor.select(true);
    editor.right();
    editor.copy();
    const auto properties = original.section_format(original[0][1]);
    editor.clear();
    editor.paste();
    CHECK(is_section_break(editor.document()[0][0]));
    CHECK(editor.document().section_format(editor.document()[0][0]) == properties);
    std::filesystem::remove(path);
}

// Unknown section flags and extra bytes are reported in plain language for later blocking.
TEST(word_sections_report_unexplained_data) {
    std::string bytes = section_test_file();
    const size_t properties_at = (static_cast<unsigned char>(bytes[22]) |
                                 static_cast<unsigned char>(bytes[23]) << 8) * 128;
    bytes[properties_at] = 35; // The documented SEP has 34 bytes.
    bytes[properties_at + 34] = static_cast<char>(0x80); // Reserved high bit of the last SEP byte.
    WordInfo info;
    const auto document = parse_word(bytes, info);
    CHECK(!info.not_understood.empty());
    CHECK(!document[0].empty());
}

// A section break pasted into a document without sections must also list the text after it.
TEST(word_pasted_section_break_covers_the_text_after_it) {
    Document document({std::u32string(U"before"), std::u32string(U"after")});
    SectionProperties two_columns;
    two_columns.columns = 2;
    const char32_t section_break = document.import_section(two_columns);
    document = Document({std::u32string(U"before") + section_break, std::u32string(U"after")});
    document.set_section_formats({two_columns});
    size_t lost_count = 0;
    const std::string saved = format_word(document, WordInfo(), lost_count);
    // The section table starts at the page named by header bytes 24-25; its first word counts the entries.
    const size_t table_at = (static_cast<unsigned char>(saved[24]) | static_cast<unsigned char>(saved[25]) << 8) * 128;
    CHECK(saved[table_at] == 2);   // the break-ended section and the closing entry
    WordInfo info;
    const Document reopened = parse_word(saved, info);
    CHECK(info.not_understood.empty());
    CHECK(reopened.section_format(reopened[0].back()).columns == 2);
    CHECK(reopened.final_section.columns == 1);
}

// Make synthetic places without borrowing text or names from sample files.
static Anchor test_anchor(Anchor::Kind kind, size_t offset, std::string name = {}) {
    Anchor anchor;
    anchor.kind = kind;
    anchor.offset = offset;
    anchor.name = std::move(name);
    return anchor;
}

// Check each kind independently at the exact insertion, split and deletion place.
TEST(anchors_insert_split_and_character_deletion) {
    for (const auto kind : {Anchor::BookmarkStart, Anchor::BookmarkEnd, Anchor::NoteReference,
                            Anchor::NoteText, Anchor::SequenceMark, Anchor::SequenceReference}) {
        ParagraphData paragraph;
        paragraph.text = U"abc";
        paragraph.anchors = {test_anchor(kind, kind == Anchor::NoteText ? 0 : 1, "place")};
        Document document(std::vector<ParagraphData>{paragraph});
        document.insert({0, 1}, U"xy");
        const bool moves = kind != Anchor::NoteText;
        CHECK(document.paragraph_data(0).anchors[0].offset == (kind == Anchor::NoteText ? 0 : moves ? 3 : 1));
        document = Document(std::vector<ParagraphData>{paragraph});
        document.split({0, 1});
        CHECK(document.paragraph_data(moves ? 1 : 0).anchors.size() == 1);
        document = Document(std::vector<ParagraphData>{paragraph});
        document.erase_at({0, 1});
        const bool deleted = kind == Anchor::NoteReference || kind == Anchor::SequenceMark ||
                             kind == Anchor::SequenceReference;
        CHECK(document.paragraph_data(0).anchors.empty() == deleted);
        document = Document(std::vector<ParagraphData>{paragraph});
        document.erase_before({0, 2});
        CHECK(document.paragraph_data(0).anchors.empty() == deleted);
    }
}

// Distinguish empty and backwards ranges from forward ranges erased to nothing.
TEST(anchors_empty_backwards_and_collapsed_bookmarks) {
    for (const auto& endpoints : {std::pair<size_t, size_t>{1, 1}, {2, 1}, {1, 2}}) {
        ParagraphData paragraph;
        paragraph.text = U"abcd";
        paragraph.anchors = {test_anchor(Anchor::BookmarkStart, endpoints.first, "mark"),
                             test_anchor(Anchor::BookmarkEnd, endpoints.second, "mark")};
        Document document(std::vector<ParagraphData>{paragraph});
        document.erase_at({0, 1});
        CHECK(document.paragraph_data(0).anchors.empty() == (endpoints.first < endpoints.second));
        if (endpoints.first == endpoints.second) {
            document = Document(std::vector<ParagraphData>{paragraph});
            document.insert({0, 1}, U"z");
            auto moved = paragraph.anchors;
            for (auto& anchor : moved) ++anchor.offset;
            CHECK(document.paragraph_data(0).anchors == moved);
            document.split({0, 1});
            for (auto& anchor : moved) --anchor.offset;
            CHECK(document.paragraph_data(1).anchors == moved);
        }
    }
}

// Joining moves places, but a note start protects its paragraph boundary.
TEST(anchors_join_and_protected_note_boundary) {
    ParagraphData body;
    body.text = U"ab";
    ParagraphData note;
    note.text = U"cd";
    note.anchors = {test_anchor(Anchor::BookmarkEnd, 1, "mark")};
    Document document(std::vector<ParagraphData>{body, note});
    document.erase_before({1, 0});
    CHECK(document.paragraph_data(0).anchors[0].offset == 3);
    note.anchors.push_back(test_anchor(Anchor::NoteText, 0));
    document = Document(std::vector<ParagraphData>{body, note});
    CHECK((document.erase_before({1, 0}) == Position{1, 0}));
    CHECK((document.erase_at({0, 2}) == Position{0, 2}));
    CHECK(document.size() == 2);
    document.erase_range({0, 0}, {1, 2});
    CHECK(document.size() == 2);
    CHECK(document[0].empty() && document[1].empty());
    CHECK(document.paragraph_data(1).anchors.back().kind == Anchor::NoteText);
}

// Round-trip all text table kinds and reject a CP inside a paragraph mark.
TEST(anchors_word_notes_bookmarks_and_sequences) {
    ParagraphData body;
    body.text = U"a\x04 b\x05 text";
    body.anchors = {test_anchor(Anchor::NoteReference, 1), test_anchor(Anchor::NoteReference, 4),
                    test_anchor(Anchor::BookmarkStart, 0, "normal"),
                    test_anchor(Anchor::BookmarkEnd, 3, "normal"),
                    test_anchor(Anchor::BookmarkStart, 3, "empty"),
                    test_anchor(Anchor::BookmarkEnd, 3, "empty"),
                    test_anchor(Anchor::BookmarkStart, 7, "backwards"),
                    test_anchor(Anchor::BookmarkEnd, 2, "backwards"),
                    test_anchor(Anchor::BookmarkStart, 5, "across"),
                    test_anchor(Anchor::SequenceMark, 6, "figure"),
                    test_anchor(Anchor::SequenceReference, 7, "figure")};
    body.anchors.back().bookmark_name = "normal";
    body.anchors[9].value = 17;
    body.anchors[9].action = 2;
    ParagraphData note;
    note.text = U"annotation";
    note.anchors = {test_anchor(Anchor::NoteText, 0), test_anchor(Anchor::BookmarkEnd, 4, "across")};
    ParagraphData second = note;
    second.text = U"footnote";
    second.anchors.resize(1);
    const Document document(std::vector<ParagraphData>{body, note, second});
    size_t lost = 0;
    const auto bytes = format_word(document, WordInfo(), lost);
    WordInfo info;
    const auto reopened = parse_word(bytes, info);
    CHECK(info.not_understood.empty());
    CHECK(lost == 0);
    // Compare places independently of table order and the final empty paragraph.
    for (size_t paragraph = 0; paragraph < document.size(); ++paragraph) {
        const auto expected = document.paragraph_data(paragraph).anchors;
        const auto actual = reopened.paragraph_data(paragraph).anchors;
        CHECK(expected.size() == actual.size());
        for (const auto& anchor : expected)
            CHECK(std::find(actual.begin(), actual.end(), anchor) != actual.end());
    }
    // A reference into the LF half of a CR LF must report damage and retain text.
    auto damaged_bytes = bytes;
    const size_t table = (static_cast<unsigned char>(bytes[20]) |
                          static_cast<unsigned char>(bytes[21]) << 8) * 128;
    const unsigned invalid_cp = static_cast<unsigned>(body.text.size() + 1);
    damaged_bytes[table + 4] = static_cast<char>(invalid_cp);
    WordInfo damaged_info;
    const auto retained = parse_word(damaged_bytes, damaged_info);
    CHECK(!damaged_info.not_understood.empty());
    CHECK(retained.paragraphs() == reopened.paragraphs());
}

// Undo restores the places changed by typing, splitting and either deletion key.
TEST(anchors_history_restores_each_edit) {
    ParagraphData paragraph;
    paragraph.text = U"abcd";
    paragraph.anchors = {test_anchor(Anchor::BookmarkStart, 1, "mark"),
                         test_anchor(Anchor::BookmarkEnd, 3, "mark"),
                         test_anchor(Anchor::SequenceMark, 2, "sequence")};
    for (unsigned edit = 0; edit < 4; ++edit) {
        Editor editor;
        load_editor_document(editor, {paragraph});
        const auto before = editor.document().paragraph_data(0);
        if (edit == 0) editor.type(U"z");
        if (edit == 1) editor.enter();
        if (edit == 2) editor.delete_char();
        if (edit == 3) { editor.right(); editor.backspace(); }
        editor.undo();
        CHECK(editor.document().paragraph_data(0) == before);
    }
}

// Check the maintainer samples without publishing their private body text.
TEST(anchors_samples_and_typing_at_start) {
    const auto root = std::filesystem::path(EP_SAMPLES).parent_path();
    for (const std::string filename : {"BOOK.DOC", "CLAUDE.DOC", "CLAUDE2.DOC"}) {
        const auto path = root / filename;
        if (!std::filesystem::exists(path)) {
            std::printf("  skip missing anchor sample %s\n", filename.c_str());
            continue;
        }
        WordInfo info;
        auto document = parse_word(read_file(path.string()), info);
        for (unsigned typed = 0; typed < 2; ++typed) {
            // Locate bookmark contents through paragraph places, including cross-paragraph ranges.
            std::vector<std::u32string> marked;
            size_t references = 0;
            size_t notes = 0;
            for (size_t paragraph = 0; paragraph < document.size(); ++paragraph)
                for (const auto& start : document.paragraph_data(paragraph).anchors) {
                    if (start.kind == Anchor::NoteReference) ++references;
                    if (start.kind == Anchor::NoteText) ++notes;
                    if (start.kind != Anchor::BookmarkStart) continue;
                    for (size_t ending = paragraph; ending < document.size(); ++ending)
                        for (const auto& end : document.paragraph_data(ending).anchors) {
                            if (end.kind != Anchor::BookmarkEnd || end.name != start.name) continue;
                            if (Position{ending, end.offset} < Position{paragraph, start.offset}) continue;
                            std::u32string text;
                            for (size_t part = paragraph; part <= ending; ++part) {
                                const size_t begin = part == paragraph ? start.offset : 0;
                                const size_t limit = part == ending ? end.offset : document[part].size();
                                text += document[part].substr(begin, limit - begin);
                            }
                            marked.push_back(text);
                        }
                }
            if (filename == "BOOK.DOC") {
                for (const auto expected : {U"two", U"four five", U"nine"})
                    CHECK(std::find(marked.begin(), marked.end(), expected) != marked.end());
            } else {
                CHECK(references == 2);
                CHECK(notes == 2);
            }
            if (filename == "CLAUDE2.DOC") {
                CHECK(std::count(marked.begin(), marked.end(), U"bookmark") == 2);
                size_t breaks = 0;
                for (const auto& paragraph : document.paragraphs())
                    breaks += static_cast<size_t>(std::count_if(paragraph.begin(), paragraph.end(), is_section_break));
                CHECK(breaks == 0 && document.has_final_section);
            }
            document.insert({0, 0}, U"typed ");
        }
    }
}

// Count either half of a note link without relying on its visible reference character.
static size_t anchor_count(const Document& document, Anchor::Kind kind) {
    size_t count = 0;
    for (const auto& paragraph : editing_snapshot(document))
        for (const auto& anchor : paragraph.anchors) count += anchor.kind == kind;
    return count;
}

// Move by document positions so tests exercise the same boundary movement as the keyboard.
static void anchor_move(Editor& editor, Position target) {
    editor.select(false);
    editor.doc_start();
    while (editor.cursor() < target) editor.right();
}

// A small body with three independently linked notes and three named ranges.
static std::vector<ParagraphData> anchor_fixture() {
    ParagraphData body;
    body.text = U"ab\x05 cd\x05 ef\x05 gh";
    body.anchors = {test_anchor(Anchor::NoteReference, 2), test_anchor(Anchor::NoteReference, 6),
                    test_anchor(Anchor::NoteReference, 10)};
    for (size_t range = 0; range < 3; ++range) {
        body.anchors.push_back(test_anchor(Anchor::BookmarkStart, range * 4, "mark" + std::to_string(range)));
        body.anchors.push_back(test_anchor(Anchor::BookmarkEnd, range * 4 + 2, "mark" + std::to_string(range)));
    }
    ParagraphData note;
    note.text = U"note one";
    note.anchors = {test_anchor(Anchor::NoteText, 0)};
    auto second = note;
    second.text = U"note two";
    auto third = note;
    third.text = U"note three";
    return {body, note, second, third};
}

// Each command must replay exactly and restore its original note links on undo.
static void anchor_replay(Editor& editor, const std::function<void()>& operation) {
    const auto before = editing_snapshot(editor.document());
    operation();
    const auto after = editing_snapshot(editor.document());
    CHECK(anchor_count(editor.document(), Anchor::NoteReference) == anchor_count(editor.document(), Anchor::NoteText));
    editor.undo();
    CHECK(editing_snapshot(editor.document()) == before);
    editor.redo();
    CHECK(editing_snapshot(editor.document()) == after);
}

// Reproduce the three insertions verified by the maintainer in Word 5.5.
TEST(anchor_word_insertion_edges) {
    ParagraphData body;
    body.text = U"Here is a bookmark";
    body.anchors = {test_anchor(Anchor::BookmarkStart, 0, "empty"),
                    test_anchor(Anchor::BookmarkEnd, 0, "empty"),
                    test_anchor(Anchor::BookmarkStart, 10, "word"),
                    test_anchor(Anchor::BookmarkEnd, 18, "word")};
    Editor editor;
    load_editor_document(editor, {body});
    anchor_replay(editor, [&] { editor.type(U"11"); });
    anchor_move(editor, {0, 12});
    anchor_replay(editor, [&] { editor.type(U"22"); });
    anchor_move(editor, {0, 22});
    anchor_replay(editor, [&] { editor.type(U"33"); });
    CHECK(editor.document()[0] == U"11Here is a 22bookmark33");
    for (const auto& anchor : editor.document().paragraph_data(0).anchors) {
        if (anchor.name == "empty") CHECK(anchor.offset == 2);
        if (anchor.name == "word") CHECK(anchor.offset == (anchor.kind == Anchor::BookmarkStart ? 14 : 24));
    }
}

// Reference deletion, mixed-area selection and protected note selections share history steps.
TEST(anchor_editor_note_deletion) {
    for (unsigned command = 0; command < 4; ++command) {
        Editor editor;
        load_editor_document(editor, anchor_fixture());
        anchor_move(editor, {0, 2});
        anchor_replay(editor, [&] {
            if (command == 0) editor.delete_char();
            if (command == 1) { editor.right(); editor.backspace(); }
            if (command >= 2) {
                editor.select(true);
                editor.doc_end();
                if (command == 2) editor.delete_char();
                else editor.type(U"replacement");
            }
        });
        CHECK(anchor_count(editor.document(), Anchor::NoteText) == (command < 2 ? 2 : 0));
    }
    Editor editor;
    load_editor_document(editor, anchor_fixture());
    anchor_move(editor, {1, 2});
    editor.select(true);
    while (editor.cursor() < Position{2, 4}) editor.right();
    anchor_replay(editor, [&] { editor.delete_char(); });
    CHECK(editor.document()[1] == U"no");
    CHECK(editor.document()[2] == U" two");
    CHECK(anchor_count(editor.document(), Anchor::NoteText) == 3);
}

// Clipboard notes follow their references; bookmarks move only when their names are free.
TEST(anchor_editor_clipboard_links) {
    Editor editor;
    load_editor_document(editor, anchor_fixture());
    editor.select(true);
    for (unsigned character = 0; character < 3; ++character) editor.right();
    editor.copy();
    editor.select(false);
    editor.line_end();
    anchor_replay(editor, [&] { editor.paste(); });
    CHECK(anchor_count(editor.document(), Anchor::NoteText) == 4);
    CHECK(editor.document()[4] == U"note one");
    CHECK(anchor_count(editor.document(), Anchor::BookmarkStart) == 3);
    editor.clear();
    anchor_replay(editor, [&] { editor.paste(); });
    CHECK(anchor_count(editor.document(), Anchor::NoteText) == 1);
    CHECK(anchor_count(editor.document(), Anchor::BookmarkStart) == 1);
    anchor_move(editor, {1, 0});
    editor.select(true);
    editor.doc_end();
    editor.copy();
    editor.clear();
    anchor_replay(editor, [&] { editor.paste(); });
    CHECK(editor.document()[0] == U"note one");
    CHECK(anchor_count(editor.document(), Anchor::NoteText) == 0);
}

// A divider occupies a layout row without becoming document text or a cursor stop.
TEST(anchor_notes_layout_and_plain_text) {
    Editor editor;
    load_editor_document(editor, anchor_fixture());
    CHECK(editor.layout().lines().size() == 5);
    CHECK(editor.layout().lines()[1].footnotes);
    CHECK(editor.layout().line_of({1, 0}) == 2);
    editor.down();
    CHECK(editor.cursor().paragraph == 1);
    editor.up();
    CHECK(editor.cursor().paragraph == 0);
    const auto path = (std::filesystem::temp_directory_path() / "ep-notes-text.txt").string();
    editor.save(path, Editor::FileFormat::Text, [](const std::string&) { return true; });
    CHECK(read_file(path).find("Footnotes") == std::string::npos);
    CHECK(read_file(path).find("note one") != std::string::npos);
    std::filesystem::remove(path);
}

// Fixed-seed mixed editing repeatedly checks link counts, bounds, persistence and full undo.
TEST(anchor_seeded_editing) {
    const auto started = std::chrono::steady_clock::now();
    auto paragraphs = anchor_fixture();
    paragraphs[0].text += kFirstSectionBreak;
    Document document(paragraphs);
    SectionProperties section;
    section.columns = 2;
    document.set_section_formats({section});
    const auto path = (std::filesystem::temp_directory_path() / "ep-anchor-random.doc").string();
    size_t lost = 0;
    write_file(path, format_word(document, WordInfo(), lost));
    Editor editor;
    editor.load(path);
    const auto before = editing_snapshot(editor.document());
    unsigned seed = 937;
    for (unsigned edit = 0; edit < 320; ++edit) {
        seed = seed * 1664525u + 1013904223u;
        const size_t paragraph = (seed >> 8) % editor.document().size();
        anchor_move(editor, {paragraph, (seed >> 16) % (editor.document()[paragraph].size() + 1)});
        switch (seed % 10) {
            case 0: editor.type(U"xy"); break;
            case 1: editor.enter(); break;
            case 2: editor.backspace(); break;
            case 3: editor.delete_char(); break;
            case 4: editor.select(true); editor.right(); editor.right(); editor.delete_char(); break;
            case 5: editor.select(true); editor.right(); editor.cut(); break;
            case 6: editor.select(true); editor.right(); editor.copy(); break;
            case 7: editor.paste(); break;
            case 8: editor.search.text = U"x"; editor.search.replacement = U"z"; editor.replace_all(); break;
            case 9: editor.page_break(); break;
        }
        CHECK(anchor_count(editor.document(), Anchor::NoteReference) == anchor_count(editor.document(), Anchor::NoteText));
        for (const auto& data : editing_snapshot(editor.document()))
            for (const auto& anchor : data.anchors) CHECK(anchor.offset <= data.text.size());
        if (edit % 20 == 0) {
            WordInfo info;
            const auto reopened = parse_word(format_word(editor.document(), WordInfo(), lost), info);
            CHECK(info.not_understood.empty());
            // Word splits at every form feed; the editor also permits one inside a paragraph.
            // Normalize a separate expected document to compare the same text and anchor places.
            Document expected_document = editor.document();
            for (size_t part = 0; part < expected_document.size(); ++part) {
                const auto& text = expected_document[part];
                const auto boundary = std::find_if(text.begin(), text.end(), is_break);
                if (boundary != text.end() && boundary + 1 != text.end())
                    expected_document.split({part, static_cast<size_t>(boundary - text.begin()) + 1});
                if (!expected_document[part].empty() && is_break(expected_document[part].back()) &&
                    part + 1 < expected_document.size()) {
                    auto source = expected_document.paragraph_data(part);
                    auto destination = expected_document.paragraph_data(part + 1);
                    std::erase_if(source.anchors, [&](const Anchor& anchor) {
                        if (anchor.offset != source.text.size() || anchor.kind == Anchor::NoteText) return false;
                        auto moved = anchor;
                        moved.offset = 0;
                        destination.anchors.push_back(moved);
                        return true;
                    });
                    expected_document.splice(part, 2, {source, destination});
                }
            }
            CHECK(reopened.paragraphs() == expected_document.paragraphs());
            CHECK(reopened.size() == expected_document.size());
            for (size_t part = 0; part < std::min(reopened.size(), expected_document.size()); ++part) {
                const auto expected = expected_document.paragraph_data(part).anchors;
                const auto actual = reopened.paragraph_data(part).anchors;
                CHECK(expected.size() == actual.size());
                for (const auto& anchor : expected)
                    CHECK(std::find(actual.begin(), actual.end(), anchor) != actual.end());
                for (const auto character : reopened[part]) if (is_section_break(character))
                    CHECK(reopened.section_format(character) == expected_document.section_format(character));
            }
        }
    }
    while (editor.can_undo()) editor.undo();
    CHECK(editing_snapshot(editor.document()) == before);
    // Far more than it should need: this only catches editing that has become hopelessly slow.
    CHECK(std::chrono::steady_clock::now() - started < std::chrono::seconds(kSlowComputer ? 60 : 2));
    std::filesystem::remove(path);
}

// Complete ranges move on Cut, partial ranges vanish on Paste, and sequences follow their characters.
TEST(anchor_bookmark_and_sequence_clipboard) {
    ParagraphData body;
    body.text = U"abcdef";
    body.anchors = {test_anchor(Anchor::BookmarkStart, 1, "range"),
                    test_anchor(Anchor::BookmarkEnd, 4, "range"),
                    test_anchor(Anchor::SequenceMark, 2, "counter"),
                    test_anchor(Anchor::SequenceReference, 3, "counter")};
    body.anchors[2].value = 7;
    body.anchors[3].bookmark_name = "range";
    Editor editor;
    load_editor_document(editor, {body});
    anchor_move(editor, {0, 1});
    editor.select(true);
    for (unsigned character = 0; character < 3; ++character) editor.right();
    anchor_replay(editor, [&] { editor.cut(); });
    CHECK(anchor_count(editor.document(), Anchor::BookmarkStart) == 0);
    editor.select(false);
    editor.doc_end();
    anchor_replay(editor, [&] { editor.paste(); });
    CHECK(anchor_count(editor.document(), Anchor::BookmarkStart) == 1);
    CHECK(anchor_count(editor.document(), Anchor::SequenceMark) == 1);
    CHECK(anchor_count(editor.document(), Anchor::SequenceReference) == 1);
    editor.doc_start();
    anchor_replay(editor, [&] { editor.paste(); });
    CHECK(anchor_count(editor.document(), Anchor::BookmarkStart) == 1);
    CHECK(anchor_count(editor.document(), Anchor::SequenceMark) == 2);
    editor.select(true);
    editor.right();
    editor.copy();
    editor.clear();
    anchor_replay(editor, [&] { editor.paste(); });
    CHECK(anchor_count(editor.document(), Anchor::BookmarkStart) == 0);
}

// Replacing a reference must insert its copied note between the surviving neighbours.
TEST(anchor_paste_replaces_reference) {
    Editor editor;
    load_editor_document(editor, anchor_fixture());
    anchor_move(editor, {0, 10});
    editor.select(true);
    editor.right();
    editor.copy();
    anchor_move(editor, {0, 2});
    editor.select(true);
    editor.right();
    anchor_replay(editor, [&] { editor.paste(); });
    CHECK(editor.document()[1] == U"note three");
    CHECK(editor.document()[2] == U"note two");
    CHECK(editor.document()[3] == U"note three");
}

// Empty and reversed bookmark endpoints follow Word's selection-deletion rules.
TEST(bookmark_selection_deletion_rules) {
    for (const bool backwards : {false, true}) {
        ParagraphData paragraph;
        paragraph.text = U"abcdefgh";
        Anchor start;
        start.name = "spot";
        start.offset = backwards ? 5 : 3;
        paragraph.anchors.push_back(start);
        start.kind = Anchor::BookmarkEnd;
        start.offset = 3;
        paragraph.anchors.push_back(start);
        Document covered({paragraph});
        covered.erase_range({0, 1}, {0, 6});
        CHECK(anchor_count(covered, Anchor::BookmarkStart) == 0);
        Document edge({paragraph});
        edge.erase_range({0, 0}, {0, 3});
        CHECK(anchor_count(edge, Anchor::BookmarkStart) == 1);
        Document partial({paragraph});
        partial.erase_range({0, 4}, {0, 6});
        CHECK(anchor_count(partial, Anchor::BookmarkStart) == 1);
        Document backspace({paragraph});
        backspace.erase_before({0, 4});
        CHECK(anchor_count(backspace, Anchor::BookmarkStart) == 1);
        Document forward_delete({paragraph});
        forward_delete.erase_at({0, 3});
        CHECK(anchor_count(forward_delete, Anchor::BookmarkStart) == 1);
    }
}

// Synthetic FIB mutations must block Word writes without hiding usable body text.
TEST(word_unsupported_blocks_every_save_name) {
    size_t lost = 0;
    const auto original = format_word(Document({U"readable body"}), WordInfo{}, lost);
    const auto input = (std::filesystem::temp_directory_path() / "ep-unsupported.doc").string();
    const auto output = (std::filesystem::temp_directory_path() / "ep-blocked.doc").string();
    for (const size_t offset : {size_t{6}, size_t{117}, size_t{109}, size_t{116}, size_t{122}, size_t{126}}) {
        auto bytes = original;
        bytes[offset] = static_cast<char>(offset == 117 ? 4 : 255);
        write_file(input, bytes);
        Editor editor;
        CHECK(!editor.load(input).empty());
        CHECK(editor.document()[0] == U"readable body");
        write_file(output, "sentinel");
        bool refused = false;
        try { editor.save(output, Editor::FileFormat::Word); }
        catch (const std::runtime_error&) { refused = true; }
        CHECK(refused);
        CHECK(read_file(output) == "sentinel");
        editor.clear();
        CHECK(editor.save(output, Editor::FileFormat::Word).empty());
    }
    std::filesystem::remove(input);
    std::filesystem::remove(output);
}

// Non-document Word containers and autosaves must never be read as plain text.
TEST(word_container_rejections) {
    size_t lost = 0;
    const auto original = format_word(Document({U"body"}), WordInfo{}, lost);
    for (const size_t offset : {size_t{2}, size_t{96}, size_t{117}}) {
        for (const unsigned value : {1U, 2U, 3U}) {
            if (offset == 117 && value != 2) continue;
            auto bytes = original;
            bytes[offset] = static_cast<char>(value);
            CHECK(is_word_file(bytes));
            WordInfo info;
            bool refused = false;
            try { parse_word(bytes, info); }
            catch (const std::runtime_error& error) {
                refused = std::string(error.what()).find("cannot be opened as a document") != std::string::npos;
            }
            CHECK(refused);
        }
    }
}

// Loss confirmations run before writing; declining leaves the destination intact.
TEST(word_loss_confirmation_before_write) {
    const auto path = (std::filesystem::temp_directory_path() / "ep-loss-confirm.doc").string();
    Editor editor;
    editor.type(U"\U0001f600");
    write_file(path, "sentinel");
    for (const auto format : {Editor::FileFormat::Word, Editor::FileFormat::Text}) {
        bool asked = false;
        try {
            editor.save(path, format, [&](const std::string& warning) {
                asked = !warning.empty();
                CHECK(read_file(path) == "sentinel");
                return false;
            });
        } catch (const std::runtime_error&) {}
        CHECK(asked);
        CHECK(read_file(path) == "sentinel");
    }
    editor.save(path, Editor::FileFormat::Word, [](const std::string&) { return true; });
    WordInfo info;
    CHECK(parse_word(read_file(path), info)[0] == U"?");
    std::filesystem::remove(path);
}

// Every available Word document must open without a limitation message.
TEST(all_local_word_samples_understood) {
    for (const auto& folder : {"var/samples", "var/samples/word55"}) {
        if (!std::filesystem::exists(folder)) {
            skipped = true;
            continue;
        }
        for (const auto& entry : std::filesystem::directory_iterator(folder)) {
            if (entry.path().extension() != ".DOC") continue;
            const auto bytes = read_file(entry.path().string());
            if (!is_word_file(bytes)) continue;
            WordInfo info;
            parse_word(bytes, info);
            CHECK(info.not_understood.empty());
        }
    }
}

// Reserved property bits and oversized prefixes cannot silently pass through opening.
TEST(word_unknown_property_bits) {
    for (const bool character : {false, true}) {
        const std::vector<std::pair<size_t, unsigned>> changes = character ?
            std::vector<std::pair<size_t, unsigned>>{{4, 1}, {6, 8}, {7, 1}, {8, 1}} :
            std::vector<std::pair<size_t, unsigned>>{{1, 64}, {2, 128}, {17, 128},
                                                     {18, 128}, {19, 128}, {108, 1}};
        for (const auto& change : changes) {
            ParagraphData paragraph;
            paragraph.text = U"body";
            FormatBytes prefix(change.first + 1, '\0');
            prefix[change.first] = static_cast<char>(change.second);
            if (character) paragraph.char_formats.assign(4, prefix);
            else paragraph.para_format = prefix;
            size_t lost = 0;
            WordInfo info;
            const auto bytes = format_word(Document({paragraph}), info, lost);
            const auto loaded = parse_word(bytes, info);
            CHECK(loaded[0] == U"body");
            CHECK(!info.not_understood.empty());
        }
    }
}

// Damaged formatting and table pointers leave the body visible, with an explanation.
TEST(word_damaged_tables_keep_text) {
    size_t lost = 0;
    const auto original = format_word(Document({U"body"}), WordInfo{}, lost);
    for (const size_t offset : {size_t{18}, size_t{20}, size_t{24}, size_t{28}, size_t{106}, size_t{383}}) {
        auto bytes = original;
        bytes[offset] = static_cast<char>(255);
        WordInfo info;
        const auto loaded = parse_word(bytes, info);
        CHECK(loaded[0] == U"body");
        CHECK(!info.not_understood.empty());
    }
}

// Build invented PAP prefixes with explicit geometry, independently of the decoder.
static ParagraphData screen_paragraph(std::u32string text, unsigned alignment = 0,
                                      int left = 0, int right = 0, int first = 0,
                                      int spacing = 240, int before = 0, int after = 0) {
    ParagraphData paragraph;
    paragraph.text = std::move(text);
    paragraph.para_format.assign(16, '\0');
    paragraph.para_format[1] = static_cast<char>(alignment);
    // PAP words from the 1989 Appendix: right/left/first/line/before/after.
    const std::vector<int> words{right, left, first, spacing, before, after};
    for (size_t word = 0; word < words.size(); ++word) {
        paragraph.para_format[4 + word * 2] = static_cast<char>(words[word] & 255);
        paragraph.para_format[5 + word * 2] = static_cast<char>((static_cast<unsigned>(words[word]) >> 8) & 255);
    }
    return paragraph;
}

TEST(paragraph_screen_alignment_and_prefix) {
    PageSetup page;
    page.columns = 12;
    Layout layout;
    for (unsigned alignment = 0; alignment < 4; ++alignment) {
        Document document({screen_paragraph(U"cat dog  ", alignment, 144, 144)});
        layout.build(document, page);
        const size_t expected = alignment == 1 ? 2 : alignment == 2 ? 4 : 1;
        CHECK(layout.column_of({0, 0}) == expected);
        CHECK(layout.column_of({0, 7}) == expected + 7);
        CHECK(layout.position_at(0, expected) == Position(0, 0));
    }
    auto paragraph = screen_paragraph(U"abc", 2, 288, 144, -144, -80, 240, 480);
    auto decoded = paragraph_layout(paragraph.para_format);
    CHECK(decoded.left == 288 && decoded.right == 144 && decoded.first == -144);
    CHECK(decoded.spacing == -80 && decoded.before == 240 && decoded.after == 480);
    CHECK(!paragraph_layout({}).styled);
    CHECK(paragraph_layout({}).alignment == ParagraphLayout::Left);
    CHECK(paragraph_layout(FormatBytes(7, '\0')).left == 0);
    paragraph.para_format[0] = 63; // fStyled plus paragraph-standard style 31.
    decoded = paragraph_layout(paragraph.para_format);
    CHECK(decoded.styled && decoded.style == 31);
    layout.build(Document({paragraph}), page);
    CHECK(layout.column_of({0, 0}) == 0);
    CHECK(layout.lines().size() == 1);
}

TEST(paragraph_screen_indent_and_justified_mapping) {
    PageSetup page;
    page.columns = 12;
    Layout layout;
    layout.build(Document({screen_paragraph(U"one two three four five", 0, 288, 144, -144)}), page);
    CHECK(layout.lines()[0].origin == 1);
    CHECK(layout.lines()[1].origin == 2);
    layout.build(Document({screen_paragraph(U"one two three four five", 0, 144, 0, 288)}), page);
    CHECK(layout.lines()[0].origin == 3);
    CHECK(layout.lines()[1].origin == 1);
    page.columns = 10;
    Document justified({screen_paragraph(U"cat dog bird fox", 3)});
    layout.build(justified, page);
    CHECK(!layout.lines()[0].columns.empty());
    CHECK(layout.column_of({0, 4}) == 7);
    for (size_t offset = 0; offset < layout.lines()[0].length; ++offset)
        CHECK(layout.position_at(0, layout.column_of({0, offset})) == Position(0, offset));
    CHECK(layout.lines().back().columns.empty());
    layout.build(Document({screen_paragraph(U"cat dog\vbird fox", 3)}), page);
    CHECK(layout.lines()[0].columns.empty());
    for (int indent : {-32768, 32767, 65535}) {
        layout.build(Document({screen_paragraph(U"abc def", 3, indent, indent, indent)}), page);
        CHECK(!layout.lines().empty());
        CHECK(layout.lines()[0].length >= 1);
        CHECK(layout.lines()[0].origin < 12);
    }
}

TEST(paragraph_screen_spacing_pages_and_movement) {
    PageSetup page;
    page.form_lines = 3; page.top_margin = page.bottom_margin = 0;
    page.columns = 8;
    Document document({screen_paragraph(U"abcd efgh ijkl", 1, 0, 0, 0, 480, 240, 240),
                       screen_paragraph(U"end", 2)});
    Layout layout;
    layout.build(document, page);
    CHECK(layout.lines()[0].blank);
    CHECK(layout.lines()[2].blank);
    CHECK(layout.lines()[3].automatic_page);
    CHECK(layout.page_of(3) == 2 && layout.line_on_page(3) == 1);
    CHECK(!layout.lines()[layout.line_of({0, document[0].size()})].blank);
    Editor editor;
    load_editor_document(editor, {screen_paragraph(U"abcd efgh ijkl", 1, 0, 57 * 144, 0, 480, 240, 240),
                                  screen_paragraph(U"end", 2)});
    CHECK(editor.line() == 1);
    editor.down(); CHECK(editor.line() == 3);
    editor.up(); CHECK(editor.line() == 1);
    editor.line_end(); CHECK(editor.cursor().offset == 4);
    editor.line_start(); CHECK(editor.cursor().offset == 0);
    editor.page_down(2); CHECK(!editor.layout().lines()[editor.line()].blank);
    editor.doc_end(); editor.up(); CHECK(!editor.layout().lines()[editor.line()].blank);
    editor.select_all();
    CHECK(editor.selected({0, 0}));
    CHECK(editor.selected({1, 1}));
}

// A style warning belongs to presentation, never to the save-blocking limitations.
TEST(paragraph_external_style_notice) {
    const auto path = std::filesystem::temp_directory_path() / "ep-paragraph-styles.doc";
    auto paragraph = screen_paragraph(U"Invented styled text", 2, 1440);
    paragraph.para_format[0] = 61; // Low fStyled bit plus paragraph-standard style code 30.
    WordInfo info;
    info.style_sheet_name = "MONTHLY.STY";
    size_t lost = 0;
    write_file(path.string(), format_word(Document({paragraph}), info, lost));
    Editor editor;
    editor.load(path.string());
    CHECK(editor.style_notice() == "Missing style sheet: MONTHLY.STY");
    CHECK(!editor.word_save_blocked());
    CHECK(editor.column() == 1);
    std::filesystem::remove(path);
}

// Migration distinguishes untouched Blue defaults from any deliberate old colour choice.
TEST(platen_settings_migration) {
    const auto platen = color_scheme(ColorScheme::Platen);
    CHECK(parse_settings("").palette == platen);
    CHECK(parse_settings("# retained\ncolor_text = white on blue\n").palette == platen);
    CHECK(parse_settings("color_scheme = blue\n").palette == color_scheme(ColorScheme::Blue));
    auto custom = color_scheme(ColorScheme::Blue);
    custom.parts[static_cast<size_t>(ColorPart::Ribbon)] = {Color::Red, Color::Cyan};
    CHECK(parse_settings("color_ribbon = red on cyan\n").palette == custom);
    CHECK(parse_settings("color_attributes = on\n").palette.monochrome);
    SettingsFile settings;
    settings.lines = {"# retained", "future = yes", "color_text = white on blue # text comment"};
    auto saved = format_settings(settings);
    CHECK(saved.find("color_scheme = platen\n") != std::string::npos);
    CHECK(saved.find("color_text =") == std::string::npos);
    CHECK(saved.find("# text comment") != std::string::npos);
    CHECK(saved.find("future = yes") != std::string::npos);
    settings.palette.parts[static_cast<size_t>(ColorPart::Field)].foreground = Color::Red;
    saved = format_settings(settings);
    CHECK(saved.find("color_field = red on field white") != std::string::npos);
    CHECK(parse_settings(saved).palette == settings.palette);
    reset_color_part(settings.palette, ColorPart::Field, ColorScheme::Platen);
    CHECK(settings.palette == platen);
    for (const auto scheme : {ColorScheme::Platen, ColorScheme::Blue, ColorScheme::Black, ColorScheme::BlackAndWhite}) {
        settings.palette = color_scheme(scheme);
        CHECK(parse_settings(format_settings(settings)).palette == settings.palette);
    }
}

// Palette reduction covers every named shade, including monochrome and scarce colour tables.
// Files saved by earlier builds hold every colour, with the defaults of their
// time; none of that is a choice, so they get the new look too.
TEST(platen_replaces_earlier_blue_defaults) {
    const std::string saved = "color_text = white on blue\ncolor_section_break = green\n"
        "color_double_underline = green\ncolor_strike = bright red\ncolor_combination = magenta\ncolor_hidden = dark grey\n";
    CHECK(parse_settings(saved).palette == color_scheme(ColorScheme::Platen));
    // One colour that never was a default keeps the whole palette as it is.
    CHECK(!(parse_settings(saved + "color_italic = bright red\n").palette == color_scheme(ColorScheme::Platen)));
}

// Shading must show on every page colour, and its text must stay readable.
TEST(paragraph_shading_is_visible_and_readable) {
    for (int scheme = 0; scheme < kColorSchemeCount; ++scheme) {
        const auto palette = terminal_palette(color_scheme(static_cast<ColorScheme>(scheme)));
        const auto page = effective_color(palette, ColorPart::Text);
        const auto entry = [](Color color) { return terminal_rgb(shade_index(color, 256)); };
        for (unsigned percent : {10u, 80u}) {
            const auto shaded = paragraph_shade_color(palette, percent);
            CHECK(!(shaded == entry(page.background)));
            CHECK(color_contrast(entry(page.foreground), shaded) >= (percent == 10 ? 300 : 200));
        }
    }
}

// White fields must stay white on a white page, not take a tinted neighbour.
TEST(light_scheme_fields_stay_neutral) {
    for (int scheme = 0; scheme < kColorSchemeCount; ++scheme) {
        if (scheme_name(scheme) != "Paper" && scheme_name(scheme) != "Aubergine" && scheme_name(scheme) != "Harbor") continue;
        const auto reduced = terminal_palette(color_scheme(static_cast<ColorScheme>(scheme)));
        CHECK(effective_color(reduced, ColorPart::Field).background == rgb_color(255, 255, 255));
        CHECK(!(effective_color(reduced, ColorPart::Dialog).background == rgb_color(255, 255, 255)));
    }
}

TEST(platen_shade_standins) {
    CHECK(shade_index(Color::PageBlue, 256) == 18);
    CHECK(shade_index(Color::PageBlue, 16) == 4);
    CHECK(shade_index(Color::PageBlue, 8) == 4);
    for (int shade = 17; shade <= static_cast<int>(Color::ItalicInk); ++shade) {
        CHECK(shade_index(static_cast<Color>(shade), 0) == 0);
        CHECK(shade_index(static_cast<Color>(shade), 8) < 8);
        CHECK(shade_index(static_cast<Color>(shade), 16) < 16);
        CHECK(shade_index(static_cast<Color>(shade), 256) < 256);
    }
}

// Display arithmetic is independent of curses and includes both scroll endpoints.
TEST(platen_display_measurements) {
    CHECK(ui::scroll_thumb(7, 7, 0, 5).length == 0);
    CHECK(ui::scroll_thumb(100, 20, 0, 10).length == 2);
    CHECK(ui::scroll_thumb(100, 20, 80, 10).offset == 8);
    CHECK(ui::scroll_thumb(100, 20, 40, 10).offset == 4);
#if defined(__DJGPP__)
    // The DOS furniture table uses three ASCII cells for the ellipsis.
    CHECK(ui::shortened_name("abcdefgh", 5) == "ab...");
    CHECK(ui::shortened_name("abcdefgh", 5, true) == "...gh");
    CHECK(ui::shortened_name("éééééé", 4) == "é...");
#else
    CHECK(ui::shortened_name("abcdefgh", 5) == "abcd…");
    CHECK(ui::shortened_name("abcdefgh", 5, true) == "…efgh");
    CHECK(ui::shortened_name("éééééé", 4) == "ééé…");
#endif
    CHECK(ui::file_size_label(0) == "0 B");
    CHECK(ui::file_size_label(1024) == "1 K");
    CHECK(ui::file_size_label(1025) == "2 K");
    CHECK(ui::file_size_label(1048576) == "1 M");
    std::tm civil{};
    civil.tm_year = 126; civil.tm_mon = 11; civil.tm_mday = 23; civil.tm_hour = 12;
    const auto today = std::mktime(&civil);
    CHECK(ui::file_date_label(today, today) == "Today");
    civil.tm_mday = 22;
    CHECK(ui::file_date_label(std::mktime(&civil), today) == "Yesterday");
    civil.tm_mon = 9; civil.tm_mday = 31;
    CHECK(ui::file_date_label(std::mktime(&civil), today) == "Oct 31");
    civil.tm_year = 125;
    CHECK(ui::file_date_label(std::mktime(&civil), today) == "Oct 31 2025");
    for (int columns : {80, 145}) {
        const auto plain = ui::view_geometry(ViewSettings{}, 25, columns);
        const auto centred = ui::view_geometry(ViewSettings{}, 25, columns, 65);
        const int left_gap = centred.text_left-plain.text_left;
        const int right_gap = plain.text_width-left_gap-centred.text_width;
        CHECK(left_gap+centred.text_width+right_gap == plain.text_width);
        CHECK(std::abs(left_gap-right_gap) <= 1);
    }
    // Layout centres the whole sheet: 69 cells of columns with 11 of paper on the left and 5 on the right.
    const auto sheet = ui::view_geometry(ViewSettings{}, 25, 145, 69, 11, 5);
    const int paper_left = sheet.text_left - 11, paper_right = sheet.text_left + 69 + 5;
    CHECK(std::abs((paper_left - sheet.window_left) - (sheet.window_left + sheet.window_width - paper_right)) <= 1);
    // On 80 columns the sheet doesn't fit; the text still does, and keeps clear of both borders.
    const auto narrow = ui::view_geometry(ViewSettings{}, 25, 80, 69, 11, 5);
    CHECK(narrow.text_width == 70 && narrow.text_left >= narrow.window_left);
    CHECK(narrow.text_left + narrow.text_width <= narrow.window_left + narrow.window_width);
    CHECK(ui::symbol(ui::Symbol::Step, true) == ">");
}

// New names, exact custom colours and unknown future schemes must survive saving.
TEST(all_scheme_settings) {
    for(int scheme=0;scheme<kColorSchemeCount;++scheme) {
        SettingsFile settings; settings.palette=color_scheme(static_cast<ColorScheme>(scheme));
        CHECK(parse_settings(format_settings(settings)).palette==settings.palette);
        for(int other=0;other<scheme;++other) CHECK(scheme_name(scheme)!=scheme_name(other));
        settings.palette.parts[10].foreground=Color::Red;
        CHECK(parse_settings(format_settings(settings)).palette==settings.palette);
    }
    const auto unknown=parse_settings("# keep\ncolor_scheme = Future sky\nfuture = yes\n");
    CHECK(unknown.palette==color_scheme(ColorScheme::Platen));
    CHECK(format_settings(unknown).find("color_scheme = Future sky")!=std::string::npos);
    CHECK(format_settings(unknown).find("# keep")!=std::string::npos);
    auto selected=unknown;
    selected.palette.scheme_selected=true;
    CHECK(format_settings(selected).find("color_scheme = platen")!=std::string::npos);
    // A cancelled private draft leaves every user override and the future name intact.
    auto draft=unknown.palette;
    draft.parts[10].foreground=Color::Red;
    draft=color_scheme(static_cast<ColorScheme>(6));
    CHECK(unknown.palette==color_scheme(ColorScheme::Platen));
    CHECK(unknown.unknown_scheme=="Future sky");
}
// Named limits distinguish ordinary ink, shortcut letters and break rules.
TEST(scheme_reduction_readability) {
    constexpr int kTextContrast=450, kSurfaceContrast=360, kLetterContrast=280, kBreakContrast=300; // hundredths
    for(int scheme=4;scheme<kColorSchemeCount;++scheme) {
        const auto palette=color_scheme(static_cast<ColorScheme>(scheme));
        const auto reduced=terminal_palette(palette);
        for(size_t part=0;part<kColorPartCount;++part) {
            const auto exact=effective_color(palette,static_cast<ColorPart>(part));
            const auto shown=effective_color(reduced,static_cast<ColorPart>(part));
            const int limit=part==6||part==12?kLetterContrast:part>=13&&part<=15?kBreakContrast:kTextContrast;
            CHECK(color_contrast(exact.foreground,exact.background)>=(part>0&&part<13&&part!=6&&part!=12?kSurfaceContrast:limit));
            CHECK(color_contrast(shown.foreground,shown.background)>=limit);
        }
        const std::array<size_t,4> surfaces={0,9,10,11};
        for(size_t first=0;first<surfaces.size();++first)
            for(size_t second=0;second<first;++second) {
                // A field may share the page's shade, as white fields do on a white page.
                if(surfaces[first]==static_cast<size_t>(ColorPart::Field) && surfaces[second]==static_cast<size_t>(ColorPart::Text)) continue;
                CHECK(shade_index(reduced.parts[surfaces[first]].background,256)!=shade_index(reduced.parts[surfaces[second]].background,256));
            }
    }
}
// Squared channel distances select the fixed cube and grey ramp endpoints.
TEST(nearest_colour_sums) {
    for(int entry=16;entry<256;++entry) CHECK(shade_index(terminal_rgb(entry),256)==entry);
    CHECK(shade_index(rgb_color(0,0,0),256)==16);
    CHECK(shade_index(rgb_color(255,255,255),256)==231);
    CHECK(shade_index(rgb_color(95,135,175),256)==67);
    CHECK(shade_index(rgb_color(128,128,128),256)==244);
}

// Covered surfaces retain their identity while both ink and background darken.
TEST(scheme_shadow_rules) {
    const PartColor covered{rgb_color(255,255,255),rgb_color(100,100,100)};
    const auto shaded=shadow_colors(covered,true);
    CHECK(shaded.foreground==rgb_color(70,70,70));
    CHECK(shaded.background==rgb_color(38,38,38));
}

// Stored decoration remains visible without needing an external style sheet.
TEST(normal_view_stored_borders_and_shading) {
    auto paragraph = screen_paragraph(U"Invented banner", 0);
    paragraph.para_format.resize(20, '\0');
    paragraph.para_format[0] = 1; // Stored prefix belongs to an external style.
    paragraph.para_format[18] = 50; // PAP byte 18: half shading.
    for (unsigned style = 0; style < 4; ++style) {
        paragraph.para_format[16] = static_cast<char>(16 | (style << 6)); // Box and bsc style.
        Document document(std::vector<ParagraphData>{paragraph, paragraph});
        Layout layout;
        layout.build(document, {});
        const auto decoded = paragraph_layout(paragraph.para_format);
        CHECK(decoded.border_sides == 15 && decoded.border_style == style);
        CHECK(decoded.shading == 50 && decoded.styled);
        CHECK(layout.lines().size() == 4); // One joined box, two text rows.
        CHECK(layout.lines().front().border_rule == 4);
        CHECK(layout.lines().back().border_rule == 8);
        CHECK(layout.line_of({0,0}) == 1);
        CHECK(layout.position_at(0,0) == Position(0,0));
        CHECK(layout.position_at(3,0) == Position(1,0));
    }
    for (unsigned side = 1; side <= 8; side <<= 1) {
        paragraph.para_format[16] = 32; // PAP btcLines selects individual sides.
        paragraph.para_format[17] = static_cast<char>(side | 80); // Border colour five.
        const auto decoded = paragraph_layout(paragraph.para_format);
        CHECK(decoded.border_sides == side && decoded.border_color == 5);
        Layout layout;
        layout.build(Document(std::vector<ParagraphData>{paragraph}), {});
        CHECK(layout.lines().size() == (side >= 4 ? 2 : 1));
    }
    CHECK(paragraph_layout(FormatBytes(17, '\0')).shading == 0);
}

// Section widths are already single-column widths, regardless of column count.
TEST(normal_view_section_geometry) {
    Document document({U"abcdefghijklmno", std::u32string(1,kFirstSectionBreak), U"abcdefghijklmnop"});
    SectionProperties narrow;
    narrow.column_width = 720; // Five cells, even in a four-column section.
    narrow.columns = 4;
    narrow.text_height = 480; // Two body lines.
    document.set_section_formats({narrow});
    document.has_section_table = true;
    document.final_section.column_width = 1440; // Ten cells in the final section.
    Layout layout;
    layout.build(document, {});
    CHECK(layout.columns_for(0) == 5 && layout.columns_for(2) == 10);
    CHECK(layout.widest_columns() == 10);
    CHECK(layout.lines()[0].length == 5);
    CHECK(layout.column_of({2,0}) == 0);
    CHECK(layout.position_at(layout.line_of({2,0}),0) == Position(2,0));
    CHECK(layout.pages() >= 2);
    document.final_section.column_width = 0;
    document.final_section.text_height = 0;
    layout.build(document, {});
    CHECK(layout.columns_for(2) == 1);
    document.final_section.column_width = 65535;
    layout.build(document, {});
    CHECK(layout.widest_columns() == 455);
    layout.build(Document({U"Invented plain paragraph"}), {});
    CHECK(layout.widest_columns() == 65);
    CHECK(layout.lines().size() == 1);
    CHECK(ruler_text(5) == U"[....]");
}

TEST(splash_sheet_schedule_preferences) {
    const auto sheet = splash_sheet("test-version");
    int duration = 0;
    for (const auto& step : sheet.steps) {
        CHECK(step.showing > 0 && step.showing <= kSplashHeight);
        CHECK(step.typed >= 0 && step.typed <= kSplashWidth);
        duration += step.milliseconds;
    }
    CHECK(duration >= 2700 && duration <= 3500);
    CHECK(sheet.steps.back().showing == kSplashHeight);
    CHECK(sheet.steps.back().typing == kSplashHeight);
    for (const auto& row : sheet.rows) CHECK(row.size() == kSplashWidth);
    // The clock alone decides what shows, so every computer takes the same time.
    long whole = 0;
    for (size_t step = 0; step < sheet.steps.size(); ++step) {
        CHECK(splash_moment(sheet, whole).step == step);
        whole += sheet.steps[step].milliseconds;
        CHECK(splash_moment(sheet, whole - 1).step == step && splash_moment(sheet, whole - 1).remaining == 1);
    }
    CHECK(splash_moment(sheet, whole).step == sheet.steps.size());
    CHECK(splash_moment(sheet, whole + 100000).step == sheet.steps.size());
    CHECK(parse_settings("").view.splash_screen);
    auto settings = parse_settings("splash_screen = off\n");
    CHECK(!settings.view.splash_screen);
    CHECK(!parse_settings(format_settings(settings)).view.splash_screen);
    CHECK(show_splash(true, false, true, true));
    CHECK(!show_splash(false, false, true, true));
    CHECK(!show_splash(true, true, true, true));
    CHECK(!show_splash(true, false, false, true));
    CHECK(!show_splash(true, false, true, false));
    for (int scheme = 0; scheme < kColorSchemeCount; ++scheme) {
        const auto colors = splash_colors(color_scheme(static_cast<ColorScheme>(scheme)));
        for (int count : {8, 16, 256}) {
            for (int ink : {1, 2, 3, 11, 12}) {
                const auto reduced = display_color(colors[ink], count);
                CHECK(reduced.foreground != reduced.background);
            }
        }
    }
}

TEST(splash_bounds_and_scheme_headings) {
    for (const auto& dimensions : {std::pair{80, 25}, std::pair{145, 57}, std::pair{209, 51}}) {
        const int left = (dimensions.first - kSplashWidth) / 2;
        const int roller = std::max(kSplashHeight, (dimensions.second - kSplashHeight - 5) / 2 + kSplashHeight);
        // Knobs clip at the edge, exactly as in the approved eighty-column drawing.
        CHECK(left - 3 >= 0);
        CHECK(left + kSplashWidth + 3 <= dimensions.first);
        CHECK(roller - kSplashHeight >= 0);
        CHECK(roller + 3 < dimensions.second);
    }
    const auto entries = ep::ui::scheme_list_entries();
    CHECK(entries.front().second == -1);
    CHECK(entries[1].second == 0);
    int selectable = 0;
    int headings = 0;
    for (const auto& entry : entries) {
        if (entry.second < 0) {
            ++headings;
            CHECK(entry.first != scheme_name(0));
        } else {
            CHECK(entry.first == scheme_name(entry.second));
            ++selectable;
        }
    }
    CHECK(headings == 4);
    CHECK(selectable == kColorSchemeCount);
}

TEST(splash_custom_inks_stay_readable) {
    for (const auto paper : {rgb_color(2, 3, 4), rgb_color(250, 251, 252)}) {
        auto palette = color_scheme(ColorScheme::Platen);
        palette.parts[static_cast<size_t>(ColorPart::Text)] = {paper, paper};
        palette.parts[static_cast<size_t>(ColorPart::DialogHighlight)] = {paper, paper};
        const auto surfaces = splash_colors(palette);
        CHECK(color_contrast(surfaces[SplashPaper].foreground, surfaces[SplashPaper].background) >= 450);
        CHECK(color_contrast(surfaces[SplashAccent].foreground, surfaces[SplashAccent].background) >= 270);
        CHECK(color_contrast(surfaces[SplashSoft].foreground, surfaces[SplashSoft].background) >= 450);
    }
}

// Wide fields retain one editable character and use a fixed clock in layout tests.
TEST(draft_fields_use_cells_without_replacing_text) {
    ParagraphData paragraph;
    paragraph.text = U"a\2b\3c\1";
    paragraph.char_formats.assign(paragraph.text.size(), FormatBytes(4, '\0'));
    for (size_t offset : {size_t(1), size_t(3), size_t(5)}) paragraph.char_formats[offset][3] = 0x40;
    Document document(std::vector<ParagraphData>{paragraph});
    std::tm clock{};
    clock.tm_year = 126;
    clock.tm_mon = 11;
    clock.tm_mday = 23;
    clock.tm_hour = 15;
    clock.tm_min = 5;
    Layout layout;
    layout.build(document, {}, clock);
    CHECK(layout.field_text(2, 1) == U"December 23, 2026");
    CHECK(layout.field_text(3, 1) == U"3:05 PM");
    CHECK(layout.screen_column(0, 2) == 18);
    CHECK(layout.position_at(0, 4).offset == 1);
    CHECK(layout.position_at(0, 16).offset == 2);
    CHECK(document[0] == paragraph.text);
    CHECK(format_text(document).find(char(2)) != std::string::npos);
}

// Stored stops and default tabs map one character onto a gap of screen cells.
TEST(draft_tabs_have_single_character_boundaries) {
    Document document(std::vector<std::u32string>{U"a\tb"});
    Layout layout;
    layout.build(document, {});
    CHECK(layout.screen_column(0, 2) == 5);
    CHECK(layout.position_at(0, 2).offset == 1);
    CHECK(layout.position_at(0, 4).offset == 2);
    ParagraphData paragraph;
    paragraph.text = U"a\tb";
    paragraph.para_format.assign(26, '\0');
    paragraph.para_format[22] = char(1440 & 255);
    paragraph.para_format[23] = char(1440 >> 8);
    document = Document(std::vector<ParagraphData>{paragraph});
    layout.build(document, {});
    CHECK(layout.screen_column(0, 2) == 10);
    CHECK(ruler_text(65, paragraph.para_format)[10] == U'L');
    Editor editor;
    editor.type(U"a\tb");
    editor.left();
    editor.backspace();
    CHECK(editor.document()[0] == U"ab");
    editor.undo();
    CHECK(editor.document()[0] == U"a\tb");
}

// Only a complete hidden link becomes an object; uncertain text remains editable.
TEST(draft_picture_links_are_bounded_and_atomic) {
    ParagraphData paragraph;
    paragraph.text = U".G.ART.SCR;3.25\";2.333\";Capture\vcaption words";
    paragraph.char_formats.assign(paragraph.text.size(), character_change({}, CharacterField::Hidden, 1));
    Document document(std::vector<ParagraphData>{paragraph});
    // Like Word's NEWS link, only the introducer needs the hidden attribute.
    document.format_range({0, 3}, {0, paragraph.text.size()}, [](const FormatBytes& format) {
        return character_change(format, CharacterField::Hidden, 0);
    });
    const auto picture = picture_place(document, 0);
    CHECK(picture.has_value());
    CHECK(picture->name == U"ART.SCR");
    Layout layout;
    layout.build(document, {});
    CHECK(layout.lines()[0].picture_width == 33);
    CHECK(layout.lines()[0].picture_height == 14);
    CHECK(layout.lines()[14].start == picture->end);
    CHECK(document[0] == paragraph.text);
    for (const auto& bad : {U".G.a;1\";Capture", U".G.a;-1\";2\";Capture", U".G.a;999999999999999999\";2\";Capture", U".G.a;1\";2\";unknown"}) {
        paragraph.text = bad;
        paragraph.char_formats.assign(paragraph.text.size(), character_change({}, CharacterField::Hidden, 1));
        CHECK(!picture_place(Document(std::vector<ParagraphData>{paragraph}), 0));
    }
}

// Editing a box removes its stored link in one undoable operation.
TEST(draft_picture_movement_deletion_and_undo) {
    ParagraphData paragraph;
    paragraph.text = U".G.TEST.SCR;1\";1\";Capture\vcaption";
    paragraph.char_formats.assign(paragraph.text.size(), character_change({}, CharacterField::Hidden, 1));
    const auto path = std::filesystem::temp_directory_path() / "ep-draft-picture.doc";
    size_t lost = 0;
    write_file(path.string(), format_word(Document(std::vector<ParagraphData>{paragraph}), {}, lost));
    Editor editor;
    editor.load(path.string());
    const size_t end = picture_place(editor.document(), 0)->end;
    editor.right();
    CHECK(editor.cursor().offset == end);
    editor.left();
    CHECK(editor.cursor().offset == 0);
    editor.down();
    CHECK(editor.cursor().offset == end);
    editor.up();
    CHECK(editor.cursor().offset == 0);
    editor.delete_char();
    CHECK(editor.document()[0] == U"caption");
    editor.undo();
    CHECK(editor.document()[0] == paragraph.text);
    editor.right();
    editor.backspace();
    CHECK(editor.document()[0] == U"caption");
    editor.undo();
    CHECK(editor.document()[0] == paragraph.text);
    std::filesystem::remove(path);
}

// Alignment changes the tab gap, without shifting or dropping its following text.
TEST(draft_tab_kinds_and_narrow_lines) {
    for (unsigned kind = 0; kind < 4; ++kind) {
        ParagraphData paragraph;
        paragraph.text = U"a\t12.34";
        paragraph.para_format.assign(26, '\0');
        constexpr unsigned stop_twips = 1440;
        paragraph.para_format[22] = char(stop_twips & 255);
        paragraph.para_format[23] = char(stop_twips >> 8);
        paragraph.para_format[24] = char(kind);
        Layout layout;
        Document document(std::vector<ParagraphData>{paragraph});
        layout.build(document, {});
        const size_t expected[] = {10, 8, 5, 8};
        CHECK(layout.screen_column(0, 2) == expected[kind]);
        PageSetup narrow;
        narrow.columns = 3;
        layout.build(document, narrow);
        size_t count = 0;
        for (const auto& line : layout.lines()) count += line.length;
        CHECK(count == paragraph.text.size());
    }
}

// Replacing an 8.3 target must preserve complete contents and clean up its sibling.
TEST(save_replaces_short_name) {
    const auto folder = std::filesystem::temp_directory_path() / "epsave";
    std::filesystem::create_directories(folder);
    const auto target = folder / "letter.doc";
    write_file(target.string(), "original");
    write_file(target.string(), "replacement");
    CHECK(read_file(target.string()) == "replacement");
    size_t entries = 0;
    for (const auto& entry : std::filesystem::directory_iterator(folder)) {
        CHECK(entry.path().filename() == target.filename());
        ++entries;
    }
    CHECK(entries == 1);
    std::filesystem::remove(target);
    std::filesystem::remove(folder);
}

// The quick rebuild after an edit must never differ from laying the document out anew.
// Whatever the document says no edit touched must really be the same, however many edits lie between.
TEST(document_knows_what_edits_left_alone) {
    std::mt19937 random(386);
    const auto pick = [&](size_t choices) { return static_cast<size_t>(random() % choices); };
    Document document(std::vector<std::u32string>(12, U"some words"));
    struct Moment { uint32_t version; std::vector<uint32_t> stamps; };
    std::vector<Moment> moments;
    size_t known = 0;
    for (int round = 0; round < 3000; ++round) {
        Moment now{document.version(), {}};
        for (size_t paragraph = 0; paragraph < document.size(); ++paragraph) now.stamps.push_back(document.stamp(paragraph));
        for (const Moment& earlier : moments) {
            const auto untouched = document.untouched_since(earlier.version);
            if (!untouched) continue;
            ++known;
            CHECK(untouched->before <= now.stamps.size() && untouched->after <= now.stamps.size());
            const size_t shorter = std::min(earlier.stamps.size(), now.stamps.size());
            for (size_t index = 0; index < std::min(untouched->before, shorter); ++index)
                CHECK(earlier.stamps[index] == now.stamps[index]);
            for (size_t index = 0; index < std::min(untouched->after, shorter); ++index)
                CHECK(earlier.stamps[earlier.stamps.size() - 1 - index] == now.stamps[now.stamps.size() - 1 - index]);
        }
        moments.push_back(now);
        if (moments.size() > 12) moments.erase(moments.begin());
        const Position place{pick(document.size()), pick(12)};
        switch (pick(6)) {
            case 0: document.split(place); break;
            case 1: document.erase_before({place.paragraph, 0}); break;
            case 2: document.insert(place, U"x"); break;
            case 3: document.erase_at(place); break;
            case 4: document.set_mark_format(place, FormatBytes(1, static_cast<char>(pick(3)))); break;
            default: document.splice(place.paragraph, document.size() > 9 ? 1 : 0, pick(2) ? std::vector<ParagraphData>{} : std::vector<ParagraphData>(2));
        }
        if (document.size() < 2) document.split({0, 0});
    }
    CHECK(known > 3000);
    // A document that never shared this one's past cannot tell.
    CHECK(!Document().untouched_since(document.version()));
}
static bool same_layout(const Layout& reused, const Layout& fresh) {
    if (reused.lines().size() != fresh.lines().size() || reused.pages() != fresh.pages() ||
        reused.widest_columns() != fresh.widest_columns() || reused.body_lines() != fresh.body_lines() ||
        reused.rows() != fresh.rows()) return false;
    for (size_t index = 0; index < fresh.lines().size(); ++index) {
        const Line &one = reused.lines()[index], &other = fresh.lines()[index];
        if (one.paragraph != other.paragraph || one.start != other.start || one.length != other.length ||
            one.last != other.last || one.page_number != other.page_number || one.page_line != other.page_line ||
            one.footnotes != other.footnotes || one.blank != other.blank || one.origin != other.origin ||
            one.columns != other.columns || one.outside != other.outside || one.border_rule != other.border_rule ||
            one.picture_row != other.picture_row || one.picture_height != other.picture_height ||
            one.picture_width != other.picture_width || one.automatic_page != other.automatic_page ||
            one.page_used != other.page_used || one.page_rules != other.page_rules) return false;
        if (reused.columns_for(one.paragraph) != fresh.columns_for(one.paragraph)) return false;
    }
    return true;
}
// The list with a movable gap must behave like an ordinary list, wherever its gap is.
TEST(gap_list_matches_an_ordinary_list) {
    std::mt19937 random(20261224);
    const auto pick = [&](size_t choices) { return static_cast<size_t>(random() % choices); };
    for (int round = 0; round < (kSlowComputer ? 3 : 40); ++round) {
        std::vector<std::u32string> expected(pick(60), U"start");
        ep::GapList<std::u32string> list(expected);
        for (int step = 0; step < 200; ++step) {
            const std::u32string item(pick(12), static_cast<char32_t>(U'a' + pick(26)));
            const size_t place = pick(expected.size() + 1);
            const auto spot = expected.begin() + static_cast<std::ptrdiff_t>(place);
            const size_t removed = std::min(pick(5), expected.size() - place);
            switch (pick(5)) {
                case 0: list.insert(place, item); expected.insert(spot, item); break;
                case 1: list.erase(place, removed); expected.erase(spot, spot + static_cast<std::ptrdiff_t>(removed)); break;
                case 2: {
                    // Now and then more items than the spare room holds.
                    const std::vector<std::u32string> added(pick(8) ? pick(6) : 90, item);
                    list.replace(place, removed, added);
                    const auto after = expected.erase(spot, spot + static_cast<std::ptrdiff_t>(removed));
                    expected.insert(after, added.begin(), added.end());
                    break;
                }
                case 3: list.push_back(item); expected.push_back(item); break;
                default: {
                    // Getting ready in small steps ends, and changes no item.
                    size_t steps = 0;
                    while (!list.prepare(place, 1 + pick(9))) ++steps;
                    CHECK(steps <= expected.size());
                    break;
                }
            }
            CHECK(list.size() == expected.size());
            size_t index = 0;
            for (const auto& held : list) { CHECK(held == expected[index]); ++index; }
            CHECK(index == expected.size());
            CHECK(list == ep::GapList<std::u32string>(expected));
        }
    }
}

TEST(quick_layout_matches_full_layout) {
    // A fixed generator, so a failure can be repeated: Numerical Recipes' 32-bit constants.
    uint32_t state = 12345;
    const auto pick = [&](size_t limit) {
        state = state * 1664525u + 1013904223u;
        return static_cast<size_t>(state >> 8) % limit;
    };
    // Paragraph properties: plain, boxed, boxed with space around, centred, and with tab stops.
    const auto properties = [](std::initializer_list<std::pair<size_t, int>> bytes) {
        FormatBytes format(30, '\0');
        for (const auto& [index, value] : bytes) format[index] = static_cast<char>(value);
        return format;
    };
    const std::vector<FormatBytes> kinds = {{}, properties({{16, 0x10}}), properties({{16, 0x10}, {12, 240}, {14, 240}}),
        properties({{1, 1}, {7, 2}}), properties({{22, 0x40}, {23, 6}, {24, 2}})};
    std::vector<Document> documents;
    std::vector<ParagraphData> made;
    for (size_t index = 0; index < 90; ++index) {
        ParagraphData paragraph;
        for (size_t word = pick(40); word > 0; --word) paragraph.text += word % 7 == 3 ? U"tab\tstop " : U"some words ";
        paragraph.para_format = kinds[pick(kinds.size())];
        made.push_back(paragraph);
    }
    documents.emplace_back(made);
    Anchor note;
    note.kind = Anchor::NoteText;
    made[80].anchors.push_back(note);
    documents.emplace_back(made);
    SectionProperties narrow;
    narrow.column_width = 2160;
    narrow.text_height = 4800;
    for (const auto* name : {"NEWS.DOC", "REPORT.DOC", "OCTOBER.DOC", "LETTER.DOC"}) {
        const auto path = std::filesystem::path(samples_dir()) / name;
        if (!std::filesystem::exists(path)) continue;
        WordInfo info;
        documents.push_back(parse_word(read_file(path.string()), info));
    }
    for (auto& document : documents) {
        Layout reused;
        Layout unhurried; // Asked only now and then, so work piles up over several edits.
        for (int edit = 0; edit < (kSlowComputer ? 12 : 400); ++edit) {
            const size_t paragraph = pick(document.size());
            const Position place{paragraph, pick(document[paragraph].size() + 1)};
            switch (pick(12)) {
                case 0: case 1: case 2: document.insert(place, U"a"); break;
                case 3: document.insert(place, U"longer words to wrap "); break;
                case 4: document.split(place); break;
                case 5: case 6: document.erase_before(place); break;
                case 7: document.erase_at(place); break;
                case 8: document.erase_range(place, document.clamp({paragraph + pick(3), pick(50)})); break;
                case 9: document.insert(place, std::u32string(1, pick(3) ? U'\f' : document.import_section(narrow))); break;
                case 10: {
                    auto data = document.paragraph_data(paragraph);
                    data.para_format = kinds[pick(kinds.size())];
                    document.splice(paragraph, 1, {data});
                    break;
                }
                default: {
                    const auto stored = document.stored_paragraph(paragraph);
                    document.restore(pick(document.size()), 0, {stored});
                    break;
                }
            }
            reused.build(document, {});
            Layout fresh;
            fresh.build(document, {});
            const bool same = same_layout(reused, fresh);
            CHECK(same);
            if (pick(3) == 0) document.prepare(pick(document.size()), pick(30));
            unhurried.build(document, {});
            if (pick(3) == 0) unhurried.prepare(pick(unhurried.line_count()), pick(document.size()), pick(50));
            CHECK(unhurried.line_count() == fresh.line_count());
            switch (pick(6)) {
                case 0: unhurried.settle_some(pick(40)); break;
                case 1: {
                    const size_t line = pick(fresh.line_count());
                    CHECK(unhurried.row_of(line) == fresh.row_of(line));
                    CHECK(unhurried.page_of(line) == fresh.page_of(line));
                    CHECK(unhurried.line_on_page(line) == fresh.line_on_page(line));
                    break;
                }
                case 2: {
                    const size_t row = pick(fresh.rows() + 5);
                    CHECK(unhurried.has_row(row) == fresh.has_row(row));
                    CHECK(unhurried.line_at_row(row) == fresh.line_at_row(row));
                    break;
                }
                case 3: {
                    const Position where = document.clamp({pick(document.size()), pick(80)});
                    CHECK(unhurried.line_of(where) == fresh.line_of(where));
                    CHECK(unhurried.column_of(where) == fresh.column_of(where));
                    break;
                }
                default: break; // Leave it all for later.
            }
            if (pick(12) == 0) CHECK(same_layout(unhurried, fresh));
            for (size_t line = 0; line < fresh.lines().size(); line += 1 + pick(9)) {
                CHECK(fresh.line_at_row(fresh.row_of(line)) == line);
                if (fresh.lines()[line].automatic_page) CHECK(fresh.line_at_row(fresh.row_of(line) - 1) == line);
            }
            if (!same) return; // One difference is enough to show.
        }
    }
}

// A sample of a colour is left out where the screen has nothing like it.
TEST(screen_color_samples_are_honest) {
    ScreenColors greys;
    for (size_t number = 0; number < greys.size(); ++number) {
        const int level = static_cast<int>(number) * 17; // Sixteen even steps from 0 to 255.
        greys[number] = rgb_color(level, level, level);
    }
    CHECK(screen_can_show(greys, Color::White) && !screen_can_show(greys, Color::BrightRed));
    CHECK(screen_can_show(standard_screen_colors(), Color::BrightRed));
}

// A VGA text screen shows sixteen colours, so each scheme chooses its own.
TEST(sixteen_screen_colors_serve_every_scheme) {
    for (int scheme = 0; scheme < kColorSchemeCount; ++scheme) {
        const auto palette = color_scheme(static_cast<ColorScheme>(scheme));
        const auto screen = choose_screen_colors(palette);
        const auto number_of = [&](ColorPart part) { return screen_color_numbers(screen, effective_color(palette, part)); };
        // The page and its text are what is looked at all day: they are never merged away.
        const auto page = number_of(ColorPart::Text);
        CHECK(screen[static_cast<size_t>(page.second)] == used_colors(palette)[0].colors.background);
        // Boxes stand out from the page, and the chosen line stands out in its box.
        CHECK(number_of(ColorPart::Dialog).second != page.second);
        CHECK(number_of(ColorPart::DialogHighlight).second != number_of(ColorPart::Dialog).second);
        CHECK(number_of(ColorPart::MenuHighlight).second != number_of(ColorPart::Menu).second);
        const auto fixed = terminal_palette(palette);
        CHECK(effective_color(fixed, ColorPart::MenuHighlight).background != effective_color(fixed, ColorPart::Menu).background);
        for (const auto& used : used_colors(palette)) {
            const auto [ink, surface] = screen_color_numbers(screen, used.colors);
            const int before = color_contrast(used.colors.foreground, used.colors.background);
            const int after = color_contrast(screen[static_cast<size_t>(ink)], screen[static_cast<size_t>(surface)]);
            // Text stays as readable as it was, up to the usual 4.5 to 1.
            CHECK(after >= std::min(before, 450));
        }
        CHECK(screen_can_show(screen, used_colors(palette)[0].colors.background));
        // Nothing may disappear on the PC's standard colours either.
        for (const auto& used : used_colors(palette)) {
            const auto [ink, surface] = screen_color_numbers(standard_screen_colors(), used.colors);
            const int after = color_contrast(standard_screen_colors()[static_cast<size_t>(ink)], standard_screen_colors()[static_cast<size_t>(surface)]);
            CHECK(after >= std::min(color_contrast(used.colors.foreground, used.colors.background), 280));
        }
    }
}

// A footer's dialog distance is from the bottom, but its Word value is from the top.
TEST(header_footer_history_and_bottom_distance) {
    Editor editor;
    editor.type(U"Running text");
    const auto original = editor.document().para_format(0);
    HeaderPatch patch;
    patch[0] = 2; patch[1] = 1; patch[2] = 1; patch[3] = 1; patch[4] = 720;
    editor.format_header_footer(patch);
    patch[5] = 0; // In line with the left margin, unless asked otherwise.
    CHECK(editor.document().final_section.footer_top == 15120);
    CHECK(editor.header_footer_values() == patch);
    editor.undo();
    CHECK(editor.document().para_format(0) == original);
    CHECK(!editor.document().has_final_section);
    editor.redo();
    CHECK(editor.header_footer_values() == patch);
}

// Word gives 102 as the length of 108 bytes of paragraph properties; the last 6 say where a
// positioned paragraph or picture stands. Up to 0.3.0 they were lost.
TEST(word_files_keep_positions) {
    std::string positioned(108, '\0');
    positioned[0] = 60; positioned[2] = 30; positioned[11] = 0; positioned[10] = static_cast<char>(240);
    positioned.replace(102, 6, "\xAE\xFF\xB7\xFF\xA3\xFF", 6); // right, bottom, as wide as the picture
    const std::string standard("\xB0\xFF\xBA\xFF\xA6\xFF", 6);
    std::vector<ParagraphData> paragraphs(4);
    const std::vector<FormatBytes> formats = {positioned, {}, positioned.substr(0, 102), positioned};
    for (size_t index = 0; index < paragraphs.size(); ++index) {
        paragraphs[index].text = U"Words";
        paragraphs[index].char_formats.resize(5);
        paragraphs[index].para_format = formats[index];
    }
    WordInfo info;
    size_t unencodable = 0;
    const auto bytes = format_word(Document(paragraphs), info, unencodable);
    const auto read = parse_word(bytes, info);
    CHECK(info.not_understood.empty());
    CHECK(read.para_format(0) == FormatBytes(positioned) && read.para_format(3) == FormatBytes(positioned));
    CHECK(read.para_format(1).empty());
    CHECK(read.para_format(2) == FormatBytes(positioned.substr(0, 102) + standard)); // never someone else's bytes
    // The length in the file is Word's.
    const size_t at = bytes.find(positioned);
    CHECK(at != std::string::npos && static_cast<unsigned char>(bytes[at - 1]) == 102);
}

// Position changes only the published PAP masks and words, across every prefix length.
TEST(position_bytes_and_atomic_history) {
    PositionPatch patch; patch[0] = -82; patch[1] = 2; patch[2] = -73; patch[3] = 1; patch[4] = 2880; patch[5] = 180;
    for (size_t length = 0; length <= 112; ++length) {
        FormatBytes before(length, static_cast<char>(0xA0));
        const auto after = position_change(before, patch);
        for (size_t field = 0; field < patch.size(); ++field) CHECK(position_value(after, static_cast<PositionField>(field)) == patch[field]);
        for (size_t offset = 0; offset < length; ++offset) {
            if (offset == 19) CHECK((after[offset] & 0xF0) == (before[offset] & 0xF0));
            else if (offset != 20 && offset != 21 && (offset < 102 || offset >= 108)) CHECK(after[offset] == before[offset]);
        }
        CHECK(position_change(after, patch) == after);
    }
    CHECK(position_value_valid(PositionField::Horizontal, -84) && !position_value_valid(PositionField::Horizontal, -85));
    CHECK(!position_value_valid(PositionField::VerticalFrom, 2));
    CHECK(!position_value_valid(PositionField::Width, 32768));
    Editor editor; editor.type(U"frame"); editor.enter(); editor.type(U"other");
    const auto original = editor.document().para_format(0);
    editor.place_cursor({0,0}); editor.place_cursor({1,0}, true);
    editor.format_position(patch);
    CHECK(editor.position_values() == patch);
    const auto after = editor.document().para_format(0);
    editor.undo(); CHECK(editor.document().para_format(0) == original); CHECK(editor.document().para_format(1) == original);
    editor.redo(); CHECK(editor.document().para_format(0) == after);
    auto invalid = patch; invalid[5] = -1;
    bool refused = false;
    try { editor.format_position(invalid); } catch (const std::invalid_argument&) { refused = true; }
    CHECK(refused && editor.document().para_format(0) == after);
    editor.undo(); CHECK(editor.document().para_format(0) == original); // invalid request and no-op add no history
    editor.redo(); editor.format_position(patch); editor.undo(); CHECK(editor.document().para_format(0) == original);
}

namespace {
// Collect actual visible fragments and verify that every stored character occurs once.
std::vector<PageLine> position_places(PageView& pages, const Document& document, const Layout& layout) {
    std::vector<PageLine> result;
    size_t row = 0;
    for (size_t guard = 0; guard < layout.line_count() * 3 + 10; ++guard) {
        const auto page = pages.at_row(row, document, layout);
        result.insert(result.end(), page.lines.begin(), page.lines.end());
        if (page.next >= layout.line_count()) break;
        row = page.top + static_cast<size_t>(page.height + 4);
    }
    CHECK(pages.settled(layout));
    return result;
}
void check_position_coverage(const Document& document, const Layout& layout, const std::vector<PageLine>& places) {
    std::vector<std::vector<unsigned>> seen;
    for (size_t paragraph = 0; paragraph < document.size(); ++paragraph) seen.emplace_back(document[paragraph].size(), 0);
    for (const auto& place : places) {
        const auto& line = place.text(layout);
        if (line.blank || line.footnotes) continue;
        for (size_t offset = line.start; offset < line.start + line.length; ++offset) ++seen[line.paragraph][offset];
        CHECK(place.width > 0);
    }
    for (const auto& paragraph : seen) for (auto count : paragraph) CHECK(count == 1);
}
Document position_document(unsigned columns = 1) {
    Document document;
    document.insert({0,0}, U"FRAME WORDS\vsecond row\vthird row");
    auto position = document.split({0,document[0].size()});
    document.insert(position, U"Body words that flow beside the frame and continue at their usual width below its bottom. More words on this page to test wrapping.\tTab and words.");
    for (size_t paragraph = 0; paragraph < 20; ++paragraph) {
        position = document.split({document.size()-1,document[document.size()-1].size()});
        document.insert(position, U"Several more words for the next page, with a useful length for column flow.");
    }
    document.has_section_table = document.has_final_section = true;
    document.final_section = SectionProperties{};
    document.final_section.columns = columns;
    document.final_section.column_width = 2880;
    document.final_section.text_height = 1920;
    document.final_section.page_height = 4800;
    PositionPatch patch; patch[0] = -80; patch[1] = 1; patch[2] = -71; patch[3] = 0; patch[4] = 1152; patch[5] = 0;
    document.set_para_format(0, position_change({}, patch));
    return document;
}
}

TEST(position_exclusion_fragments_pages_and_mapping) {
    for (unsigned columns : {1u,2u,4u}) {
        auto document = position_document(columns);
        Layout layout; layout.build(document, PageSetup{.layout_width=1});
        PageView pages;
        const auto places = position_places(pages, document, layout);
        check_position_coverage(document, layout, places);
        CHECK(places[0].left == 2); CHECK(places[0].width == 8);
        const auto first_page = pages.at_row(0, document, layout);
        const size_t bottom = static_cast<size_t>(first_page.body_top) + layout.paragraph_line(1);
        bool alongside = false, below = false;
        for (const auto& place : places) {
            const auto& line = place.text(layout);
            if (line.paragraph >= 1 && place.page == 1 && place.row >= bottom) { CHECK(place.width == 20); below = true; }
            if (line.paragraph == 1) {
                if (place.page == 1 && place.row < bottom) { CHECK(place.left >= 10); alongside = true; }
                if (place.page == 1 && place.row >= bottom) { CHECK(place.width == 20); below = true; }
                for (size_t offset = line.start; offset < line.start + line.length; ++offset) {
                    const Position position{line.paragraph,offset};
                    const auto mapped = pages.locate(position, document, layout);
                    CHECK(mapped == place);
                    const auto column = pages.column(position, document, layout);
                    CHECK(pages.position_at(mapped, column, document, layout) == position);
                }
            }
        }
        CHECK(alongside); CHECK(below || columns > 1);
    }
}

TEST(position_fixed_references_width_and_inline) {
    auto document = position_document();
    PositionPatch patch; patch[0] = -82; patch[2] = 720; patch[3] = 1; patch[5] = 144;
    document.set_para_format(0, position_change(document.para_format(0), patch));
    Layout layout; layout.build(document, PageSetup{.layout_width=1}); PageView pages;
    const auto frame = pages.locate(size_t(0), document, layout);
    CHECK(frame.left == 14); CHECK(frame.row == 3);
    check_position_coverage(document, layout, position_places(pages, document, layout));
    patch = {}; patch[2] = -70;
    document.set_para_format(0, position_change(document.para_format(0), patch));
    layout.build(document, PageSetup{.layout_width=1}); CHECK(layout.positioned_paragraphs().empty());
    patch = {}; patch[0] = -80; patch[2] = -71; patch[4] = -91;
    document.set_para_format(0, position_change(document.para_format(0), patch));
    layout.build(document, PageSetup{.layout_width=1}); CHECK(layout.frame_width(document,0) == 45);
    patch[4] = -92; document.set_para_format(0, position_change(document.para_format(0),patch));
    layout.build(document, PageSetup{.layout_width=1}); CHECK(layout.frame_width(document,0) == 20);
}

TEST(position_roundtrip_samples_and_mixed_values) {
    for (const char* name : {"NEWS.DOC", "REPORT.DOC", "LETTER.DOC"}) {
        const auto path = std::filesystem::path(samples_dir()) / name;
        if (!std::filesystem::exists(path)) { skipped = true; continue; }
        WordInfo info; auto document = parse_word(read_file(path.string()), info);
        const auto before = document.paragraph_data(0);
        PositionPatch patch; patch[0] = -81; patch[1] = 1; patch[2] = -73; patch[3] = 0; patch[4] = 1440; patch[5] = 120;
        document.set_para_format(0,position_change(before.para_format,patch));
        size_t lost = 0; const auto reloaded = parse_word(format_word(document,info,lost),info);
        CHECK(lost == 0); auto expected = before; expected.para_format = position_change(before.para_format,patch);
        CHECK(reloaded.paragraph_data(0) == expected);
        for (size_t paragraph = 1; paragraph < document.size(); ++paragraph) CHECK(reloaded.paragraph_data(paragraph) == document.paragraph_data(paragraph));
    }
    Editor editor; editor.type(U"first"); editor.enter(); editor.type(U"second");
    PositionPatch patch; patch[0] = -81; patch[2] = -71; patch[4] = 1440;
    editor.format_position(patch); editor.place_cursor({0,0}); editor.place_cursor({1,0},true);
    CHECK(!editor.position_values()[0]); CHECK(!editor.position_values()[4]);
    PositionPatch distance; distance[5] = 100; editor.format_position(distance);
    CHECK(position_value(editor.document().para_format(0),PositionField::Width) == -90);
    CHECK(position_value(editor.document().para_format(1),PositionField::Width) == 1440);
}

TEST(position_incremental_random_edits_match_fresh_pages) {
    auto document = position_document(2);
    Layout layout; PageSetup setup{.layout_width=1}; layout.build(document,setup); PageView pages;
    std::mt19937 random(572);
    for (size_t step = 0; step < (kSlowComputer ? 12u : 90u); ++step) {
        size_t paragraph = random() % document.size(), offset = random() % (document[paragraph].size()+1);
        switch (step % 4) {
            case 0: document.insert({paragraph,offset},U"word "); break;
            case 1: document.split({paragraph,offset}); break;
            case 2: if (offset) document.erase_before({paragraph,offset}); break;
            default: {
                PositionPatch patch; patch[0] = -80 - static_cast<int>(random()%3); patch[2] = -71; patch[4] = 576 + random()%8*144;
                document.set_para_format(paragraph,position_change(document.para_format(paragraph),patch)); break;
            }
        }
        layout.build(document,setup); Layout fresh; fresh.build(document,setup); PageView rebuilt;
        const auto actual = position_places(pages,document,layout), expected = position_places(rebuilt,document,fresh);
        CHECK(actual == expected); check_position_coverage(document,layout,actual);
    }
}

TEST(position_late_anchor_full_width_oversized_and_navigation) {
    for (int width : {576,2880,6000}) {
        auto document = position_document();
        PositionPatch patch; patch[0] = -81; patch[2] = -72; patch[4] = width;
        document.set_para_format(0,{});
        document.set_para_format(2,position_change({},patch));
        Layout layout; layout.build(document,PageSetup{.layout_width=1}); PageView pages;
        auto places = position_places(pages,document,layout);
        check_position_coverage(document,layout,places);
    }
    // A single base line can be split across a sheet; none of its characters disappear.
    auto document = position_document();
    document.final_section.text_height = 240;
    Layout layout; layout.build(document,PageSetup{.layout_width=1}); PageView pages;
    check_position_coverage(document,layout,position_places(pages,document,layout));
    Editor editor; editor.type(U"frame\vrow\vrow"); editor.enter();
    editor.type(U"Body words that wrap around the object and continue below it on the page.");
    editor.place_cursor({0,0}); PositionPatch patch; patch[0]=-80; patch[2]=-71; patch[4]=2880;
    editor.format_position(patch); editor.view_width(1); editor.place_cursor({1,0});
    const auto first = editor.cursor(); editor.down(); CHECK(editor.cursor() != first); editor.up(); CHECK(editor.cursor() == first);
    editor.line_end(); CHECK(editor.cursor().offset > first.offset); editor.line_start(); CHECK(editor.cursor() == first);
    editor.page_down(20); CHECK(editor.cursor() != first);
}

TEST(position_picture_and_running_text_share_page_mapping) {
    NEEDS_SAMPLES
    WordInfo info; auto document = parse_word(sample("NEWS"),info);
    size_t picture = 0;
    while (picture < document.size() && !picture_place(document,picture)) ++picture;
    CHECK(picture < document.size());
    if (picture == document.size()) return;
    PositionPatch patch; patch[0]=-82; patch[1]=1; patch[2]=-73; patch[4]=1440; patch[5]=144;
    document.set_para_format(picture,position_change(document.para_format(picture),patch));
    Layout layout; layout.build(document,PageSetup{.layout_width=1}); PageView pages;
    const auto places = position_places(pages,document,layout);
    CHECK(layout.line(layout.paragraph_line(picture)).picture_width <= static_cast<size_t>(layout.frame_width(document,picture)));
    check_position_coverage(document,layout,places);
    HeaderPatch running; running[0]=1;
    document.set_para_format(0,header_change(document.para_format(0),running));
    layout.build(document,PageSetup{.layout_width=1});
    const auto first = pages.at_row(0,document,layout);
    CHECK(!first.running.empty());
    check_position_coverage(document,layout,position_places(pages,document,layout));
}

// Ordinary-page reuse must notice a column break even when the wrapped-line count stays equal.
TEST(position_ordinary_page_reuse_keeps_column_breaks) {
    Document document; document.insert({0,0},U"abc\vxyz");
    const auto next = document.split({0,document[0].size()}); document.insert(next,U"body words");
    document.has_final_section = document.has_section_table = true;
    document.final_section.columns = 2;
    Layout layout; const PageSetup setup{.layout_width=1}; layout.build(document,setup); PageView pages;
    position_places(pages,document,layout);
    document.erase_at({0,3}); document.insert({0,3},std::u32string(1,14)); layout.build(document,setup);
    CHECK(!layout.same_page_shape());
    Layout fresh; fresh.build(document,setup); PageView rebuilt;
    CHECK(position_places(pages,document,layout) == position_places(rebuilt,document,fresh));
    document.insert({1,1},U"q"); layout.build(document,setup);
    CHECK(layout.same_page_shape());
    Layout final; final.build(document,setup); PageView final_pages;
    CHECK(position_places(pages,document,layout) == position_places(final_pages,document,final));
}

namespace {
Document band_document(const std::u32string& body, int frame_width = 12, int frame_top = 0) {
    ParagraphData frame; frame.text = U"BOX\vBOX";
    frame.para_format = position_change({}, {-80, 0, frame_top, 0, frame_width * 144, 0});
    ParagraphData text; text.text = body;
    Document document(std::vector<ParagraphData>{frame, text});
    document.has_final_section = document.has_section_table = true;
    document.final_section.columns = 2;
    document.final_section.column_width = 12 * 144;
    document.final_section.column_spacing = 2 * 144;
    document.final_section.text_height = 20 * 240;
    return document;
}
Position append_band(Document& document, const std::u32string& words, unsigned columns) {
    const size_t paragraph = document.size() - 1;
    document.insert({paragraph, document[paragraph].size()},
        std::u32string(1, document.import_section(document.final_section)));
    auto next = document.split({paragraph, document[paragraph].size()});
    document.insert(next, words);
    const unsigned previous_columns = document.final_section.columns;
    document.final_section.column_width = static_cast<uint16_t>(
        (document.final_section.column_width * previous_columns + document.final_section.column_spacing *
        (previous_columns - 1) - document.final_section.column_spacing * (columns - 1)) / columns);
    document.final_section.columns = columns;
    document.final_section.break_kind = 0;
    return next;
}
}

TEST(position_balances_available_rows_and_stacks_full_width_bands) {
    auto document = band_document(U"one\vtwo\vthree\vfour\vfive\vsix");
    const auto heading = append_band(document, U"Full width heading", 1);
    const auto following = append_band(document, U"More body\vmore words", 2);
    Layout layout; layout.build(document, PageSetup{.layout_width=1}); PageView pages;
    const auto places = position_places(pages, document, layout);
    check_position_coverage(document, layout, places);
    const auto first = pages.locate(Position{1,0}, document, layout);
    const auto second_column = pages.locate(Position{1,8}, document, layout);
    const auto title = pages.locate(heading, document, layout);
    const auto below = pages.locate(following, document, layout);
    CHECK(first.row == 8); // Two full-width frame rows removed from the first column.
    CHECK(second_column.left > first.left);
    CHECK(second_column.row == 6); // The next column still starts at the band's top.
    CHECK(title.left == 2 && title.width == 26 && title.row == 11);
    CHECK(below.left == 2 && below.row > title.row && below.width == 12);
    for (const auto& place : places)
        if (place.text(layout).paragraph == 1) CHECK(!place.fragment);
}

TEST(position_wraps_paragraph_again_and_hangs_trailing_spaces) {
    auto document = band_document(U"one two three four five six seven eight nine ten eleven twelve", 4);
    document.final_section.columns = 1;
    document.final_section.column_width = 12 * 144;
    Layout layout; layout.build(document, PageSetup{.layout_width=1}); PageView pages;
    const auto places = position_places(pages, document, layout);
    check_position_coverage(document, layout, places);
    std::vector<std::u32string> rows;
    for (const auto& place : places) {
        const auto& line = place.text(layout);
        if (line.paragraph == 1) rows.push_back(document[1].substr(line.start, line.length));
    }
    CHECK(rows.size() >= 4);
    CHECK(rows[0] == U"one two "); // Seven letters and one hanging space in a seven-cell gap.
    CHECK(rows[1] == U"three ");
    CHECK(rows[2] == U"four five "); // Joins the old end after "three" to the following old line.
    CHECK(rows[3] == U"six seven ");
    for (size_t offset = 0; offset <= document[1].size(); ++offset) {
        const Position position{1,offset};
        const auto place = pages.locate(position, document, layout);
        CHECK(place.text(layout).paragraph == 1);
        CHECK(pages.position_at(place, pages.column(position,document,layout),document,layout) == position);
    }
}

TEST(position_middle_frame_removes_rows_from_its_column_only) {
    auto document = band_document(U"one\vtwo\vthree\vfour\vfive\vsix\vseven\veight", 12, 2*240);
    document.set_para_format(0, {});
    const auto middle = document.split({1,8});
    document.split({middle.paragraph,0});
    document.insert(middle, U"FRAME\vFRAME");
    document.set_para_format(middle.paragraph, position_change({}, {-80,0,2*240,0,12*144,0}));
    Layout layout; layout.build(document, PageSetup{.layout_width=1}); PageView pages;
    const auto places = position_places(pages, document, layout);
    check_position_coverage(document,layout,places);
    const auto frame = pages.locate(middle,document,layout);
    for (const auto& place : places) {
        const auto& line = place.text(layout);
        if (line.paragraph == middle.paragraph || place.left != frame.left) continue;
        CHECK(place.row < frame.row || place.row >= frame.row + 2);
        CHECK(place.width == 12 && !place.fragment);
    }
}

TEST(position_news_keeps_four_then_one_then_two_column_bands) {
    NEEDS_SAMPLES
    WordInfo info; const auto document = parse_word(sample("NEWS"),info);
    Layout layout; layout.build(document, PageSetup{.layout_width=1}); PageView pages;
    const auto places = position_places(pages,document,layout);
    check_position_coverage(document,layout,places);
    const auto page = pages.at_row(0,document,layout);
    std::vector<int> columns;
    size_t four_bottom = 0, heading_top = page.height, heading_bottom = 0, two_top = page.height;
    for (const auto& place : page.lines) {
        const auto& line = place.text(layout);
        if (line.blank || line.break_rule || positioned_paragraph(document.para_format(line.paragraph))) continue;
        const auto& section = layout.section_for(line.paragraph);
        if (section.count == 4) {
            four_bottom = std::max(four_bottom,place.row);
            if (std::find(columns.begin(),columns.end(),place.left) == columns.end()) columns.push_back(place.left);
            CHECK(!place.fragment); // Nothing stands beside this band in NEWS.
        } else if (section.count == 1) {
            heading_top = std::min(heading_top,place.row); heading_bottom = std::max(heading_bottom,place.row);
            CHECK(place.width == section.width || place.fragment); // Its printed width, or beside the picture.
        } else if (section.count == 2) two_top = std::min(two_top,place.row);
    }
    CHECK(columns.size() == 4);
    const auto title = pages.locate(Position{1,0},document,layout);
    const auto title_end = pages.locate(Position{2,0},document,layout);
    CHECK(title_end.row > title.row); // The section marker stays below the title, without an extra body row.
    CHECK(four_bottom < heading_top && heading_bottom < two_top);
}

TEST(position_keeps_and_explicit_breaks_use_available_columns) {
    auto document = band_document(U"intro\vintro\vintro",4);
    document.final_section.text_height = 6*240;
    const auto kept = document.split({1,document[1].size()});
    document.insert(kept,U"alpha beta gamma delta epsilon zeta eta theta");
    auto format = position_change({}, {});
    format.resize(2); format[0] = 60; format[1] = 4;
    document.set_para_format(kept.paragraph,format);
    Layout layout; layout.build(document,PageSetup{.layout_width=1}); PageView pages;
    const auto places = position_places(pages,document,layout);
    check_position_coverage(document,layout,places);
    for (const auto& place : places) if (place.text(layout).paragraph == kept.paragraph) {
        CHECK(place.left == 16 && place.page == 1);
    }
    document.set_para_format(kept.paragraph,{});
    document.insert({1,0},U"one\16two\fthree ");
    layout.build(document,PageSetup{.layout_width=1});
    const auto after_column = pages.locate(Position{1,4},document,layout);
    const auto after_page = pages.locate(Position{1,8},document,layout);
    CHECK(after_column.left == 16 && after_column.page == 1 && after_column.row == 6);
    CHECK(after_page.page == 2 && after_page.left == 2);
    check_position_coverage(document,layout,position_places(pages,document,layout));
}

TEST(position_spacing_is_between_new_rows_and_unchanged_tail_is_reused) {
    auto document = band_document(U"one two three four five six seven eight nine ten eleven twelve",4);
    document.final_section.columns = 1;
    auto format = position_change({}, {}); format.resize(12);
    format[0] = 60; format[10] = static_cast<char>(480 & 255); format[11] = 480 >> 8;
    document.set_para_format(1,format);
    Layout layout; layout.build(document,PageSetup{.layout_width=1}); PageView pages;
    const auto places = position_places(pages,document,layout);
    check_position_coverage(document,layout,places);
    size_t previous = 0;
    for (const auto& place : places) {
        const auto& line = place.text(layout);
        if (line.paragraph != 1 || line.blank) continue;
        if (previous) CHECK(place.row == previous + 2);
        previous = place.row;
    }
    document.set_para_format(1,{});
    std::u32string words;
    for (size_t word = 0; word < 300; ++word) words += U"word ";
    document.insert({1,0},words);
    document.split({1,60}); // The edit is before the long unchanged paragraph on later pages.
    layout.build(document,PageSetup{.layout_width=1});
    position_places(pages,document,layout);
    const auto& first = pages.at_row(0,document,layout);
    const size_t second_row = first.top + first.height + 4;
    const auto& second = pages.at_row(second_row,document,layout);
    CHECK(!second.lines.empty());
    const auto retained = second.lines.data();
    document.erase_at({1,0}); document.insert({1,0},U"W");
    layout.build(document,PageSetup{.layout_width=1});
    pages.at_row(0,document,layout);
    const auto& reused = pages.at_row(second_row,document,layout);
    CHECK(reused.lines.data() == retained);
    Layout fresh; fresh.build(document,PageSetup{.layout_width=1}); PageView rebuilt;
    CHECK(position_places(pages,document,layout) == position_places(rebuilt,document,fresh));
}

TEST(position_body_edit_preserves_preceding_oversized_frame_pages) {
    auto document = band_document(U"Body words after an oversized frame.",12);
    std::u32string rows;
    for (size_t row = 0; row < 100; ++row) rows += U"row\v";
    document.insert({0,0},rows);
    Layout layout; layout.build(document,PageSetup{.layout_width=1}); PageView pages;
    position_places(pages,document,layout);
    const auto retained = pages.at_row(0,document,layout).lines.data();
    document.erase_at({1,0}); document.insert({1,0},U"b");
    layout.build(document,PageSetup{.layout_width=1});
    CHECK(pages.at_row(0,document,layout).lines.data() == retained);
    Layout fresh; fresh.build(document,PageSetup{.layout_width=1}); PageView rebuilt;
    CHECK(position_places(pages,document,layout) == position_places(rebuilt,document,fresh));
}

TEST(position_random_section_band_edits_match_fresh_pages) {
    auto document = band_document(U"alpha beta gamma delta epsilon zeta eta theta iota kappa lambda mu",4);
    append_band(document,U"A heading across the page",1);
    append_band(document,U"More words beside another frame and beyond it. Several lines follow.",2);
    Layout layout; PageView pages; const PageSetup setup{.layout_width=1};
    std::mt19937 random(60429);
    for (size_t step = 0; step < (kSlowComputer ? 20u : 200u); ++step) {
        const size_t paragraph = random() % document.size();
        const size_t offset = random() % (document[paragraph].size()+1);
        switch (random()%6) {
            case 0: document.insert({paragraph,offset},U" some words "); break;
            case 1: document.split({paragraph,offset}); break;
            case 2: document.erase_at({paragraph,offset}); break;
            case 3: document.insert({paragraph,offset},U"\16"); break;
            case 4: {
                PositionPatch patch; patch[2] = static_cast<int>(random()%6)*240;
                patch[4] = static_cast<int>(1+random()%12)*144; patch[5] = 0;
                document.set_para_format(paragraph,position_change(document.para_format(paragraph),patch)); break;
            }
            default: document.insert({paragraph,offset},U"\f"); break;
        }
        layout.build(document,setup); Layout fresh; fresh.build(document,setup); PageView rebuilt;
        const auto actual = position_places(pages,document,layout);
        const auto expected = position_places(rebuilt,document,fresh);
        CHECK(actual == expected);
        check_position_coverage(document,layout,actual);
    }
}

TEST(position_adjacent_paragraphs_share_their_frame_without_losing_rows) {
    auto document = band_document(U"second frame row",12);
    document.set_para_format(1,document.para_format(0));
    const auto body = document.split({1,document[1].size()});
    document.insert(body,U"Body after the shared frame, then more words.");
    document.set_para_format(body.paragraph,{});
    Layout layout; layout.build(document,PageSetup{.layout_width=1}); PageView pages;
    const auto places = position_places(pages,document,layout);
    check_position_coverage(document,layout,places);
    const auto first = pages.locate(Position{0,0},document,layout);
    const auto second = pages.locate(Position{1,0},document,layout);
    CHECK(second.row == first.row + layout.paragraph_line(1));
    CHECK(second.left == first.left);
    for (const auto& place : places) if (place.text(layout).paragraph == body.paragraph && place.left == first.left)
        CHECK(place.row >= first.row + layout.paragraph_line(body.paragraph));
}
