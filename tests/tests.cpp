// Tests for the editing core. A small self-contained runner: no test library
// needs installing. Run: build/ep_tests (or ctest in the build folder).
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "core/codepage.hpp"
#include "core/document.hpp"
#include "core/editor.hpp"
#include "core/layout.hpp"
#include "core/printer.hpp"
#include "core/settings.hpp"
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
    editor.save(path.string(), Editor::file_format_for(path.string()));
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
    CHECK(positions.size() == 4);
    if (positions.size() != 4) return;
    const int following_columns[] = {4, 1, 2, 1};
    for (size_t section = 0; section < positions.size(); ++section) {
        const SectionStart following = document.section_after(positions[section]);
        CHECK(following.number == section + 2);
        CHECK(following.columns == following_columns[section]);
        CHECK(following.is_empty == (section == 3));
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
    CHECK(document.section_after(positions.back()).number == 4);
    // Text after a final break in the same paragraph must suppress the ending label.
    document.insert({3, 2}, U"tail");
    CHECK(!document.section_after(positions.back()).is_empty);
}

// Both file writers retain form feeds without counting section markers as lost characters.
TEST(section_breaks_save_as_form_feeds) {
    WordInfo info;
    const Document document = parse_word(section_test_file(), info);
    CHECK(format_text(document) == "a\f\nb\f\nc\f\nd\f\n\n");
    size_t lost_count = 99;
    const std::string saved = format_word(document, info, lost_count);
    CHECK(lost_count == 0);
    CHECK(saved.substr(128, text_end_of(saved) - 128) == "a\fb\fc\fd\f");
    CHECK(section_positions(parse_word(saved, info)).empty());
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
        damaged_field(second_entry + 6, 0xFFFFFFFF, 4); // Dummy in the middle of the table.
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
    CHECK(positions.size() == 4);
    if (positions.size() != 4) return;
    const int columns[] = {1, 4, 1, 2};
    for (size_t section = 0; section < positions.size(); ++section) {
        const Position position = positions[section];
        // FormatBytes omits SEP's length byte: record byte 18 has index 17 here.
        CHECK(document.section_format(document[position.paragraph][position.offset]).at(17) == columns[section]);
        const SectionStart following = document.section_after(position);
        CHECK(following.number == section + 2);
        if (section + 1 < positions.size()) CHECK(following.columns == columns[section + 1]);
        CHECK(following.is_empty == (section == 3));
    }
}

// These samples' final form feed really ends a section, with no text following it.
TEST(word_october_and_winners_end_in_section_breaks) {
    NEEDS_SAMPLES
    for (const auto& name : {"OCTOBER", "WINNERS"}) {
        WordInfo info;
        const Document document = parse_word(sample(name), info);
        const auto positions = section_positions(document);
        CHECK(positions.size() == 1);
        if (positions.size() != 1) continue;
        CHECK(document.section_after(positions.front()).is_empty);
        CHECK(document.section_after(positions.front()).number == 2);
        CHECK(document[document.size() - 2].back() == kFirstSectionBreak);
        CHECK(document.paragraphs().back().empty());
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
        CHECK(document.size() == paragraph_marks + page_breaks + 1);              // a paragraph per mark, plus the last
        CHECK(character_count == text.size() - 2 * paragraph_marks);         // every other byte is a character
        if (document.size() != paragraph_marks + page_breaks + 1) std::printf("  in %s\n", sample_name);
    }
}

TEST(word_letter_has_its_formatting) {
    NEEDS_SAMPLES
    WordInfo info;
    Document document = parse_word(sample("LETTER"), info);
    CHECK(info.code_page == 437);
    CHECK(info.has_extras);   // summary info, not kept on save yet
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
        CHECK(saved[0x74] == original[0x74] && saved[0x7E] == original[0x7E]);                // version, code page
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
        // Sections are deliberately saved as page breaks until section tables
        // can be rebuilt after editing. Normalize only this text comparison;
        // all character, mark and paragraph formatting must still match exactly.
        CHECK(document.size() == reopened.size());
        if (document.size() != reopened.size()) continue;
        for (size_t paragraph = 0; paragraph < document.size(); ++paragraph) {
            CHECK(document[paragraph].size() == reopened[paragraph].size());
            CHECK(document.para_format(paragraph) == reopened.para_format(paragraph));
            CHECK(document.mark_format(paragraph) == reopened.mark_format(paragraph));
            if (document[paragraph].size() != reopened[paragraph].size()) continue;
            for (size_t offset = 0; offset < document[paragraph].size(); ++offset) {
                CHECK(stored_char(document[paragraph][offset]) == reopened[paragraph][offset]);
                CHECK(document.char_format(paragraph, offset) == reopened.char_format(paragraph, offset));
            }
        }
        CHECK(!reopened_info.has_extras);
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
    CHECK(editor.save(path.string(), Editor::file_format_for(path.string())).empty());
    CHECK(editor.file_format() == Editor::FileFormat::Word);
    std::string bytes = read_file(path.string());
    CHECK(is_word_file(bytes));
    CHECK(bytes[0x74] == 7);                          // version byte as Word 5.5 writes it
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
    editor.save(path.string(), Editor::FileFormat::Text);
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
    for (auto sample_name : kWordSamples) {
        std::string original = sample(sample_name);
        for (size_t length = 128; length < original.size(); length += 61) {
            std::string damaged = original.substr(0, length);
            try { WordInfo info; parse_word(damaged, info); } catch (const std::runtime_error&) {}
            ++tried;
        }
        for (size_t damaged_at = 0; damaged_at < original.size(); damaged_at += 7) {
            std::string damaged = original;
            damaged[damaged_at] = static_cast<char>(damaged[damaged_at] ^ 0xA5);
            try { WordInfo info; if (is_word_file(damaged)) parse_word(damaged, info); } catch (const std::runtime_error&) {}
            ++tried;
        }
    }
    CHECK(tried > 1000);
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
            std::string input = "color_text = " + std::string(background == Color::White ? "black" : "white") +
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
    CHECK(invalid.palette == defaults);
    const auto invisible = parse_settings("color_ribbon = cyan on cyan\ncolor_italic = blue\n");
    CHECK(invisible.palette == defaults);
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
        CHECK(formatting_part(palette, ColorPart::Text, true, false) == ColorPart::Text);
        CHECK(formatting_part(palette, ColorPart::Text, false, true) == ColorPart::Text);
        for (const auto optional : {ColorPart::Bold, ColorPart::Underline}) {
            palette.parts[static_cast<size_t>(optional)].foreground = Color::BrightCyan;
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
    CHECK(inherited.palette == color_scheme(ColorScheme::Blue));
    auto palette = inherited.palette;
    palette.parts[static_cast<size_t>(ColorPart::Text)].foreground = Color::BrightGreen;
    CHECK(effective_color(palette, ColorPart::Bold).foreground == Color::BrightGreen);
    CHECK(effective_color(palette, ColorPart::Underline).foreground == Color::BrightGreen);
    palette.parts[static_cast<size_t>(ColorPart::Bold)].foreground = Color::BrightWhite;
    palette.parts[static_cast<size_t>(ColorPart::Underline)].foreground = Color::BrightCyan;
    CHECK(formatting_part(palette, ColorPart::Text, true, true) == ColorPart::Bold);
}
