// Tests for the editing core. A small self-contained runner: no test library
// needs installing. Run: build/ep_tests (or ctest in the build folder).
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "core/document.hpp"
#include "core/editor.hpp"
#include "core/layout.hpp"
#include "core/printer.hpp"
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
        CHECK(same(document, reopened));
        CHECK(!reopened_info.has_extras);
        if (!same(document, reopened)) std::printf("  in %s\n", sample_name);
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
