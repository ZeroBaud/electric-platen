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

std::u32string U(const char* s) { return from_utf8(s); }

std::vector<std::u32string> texts(const std::u32string& text, size_t width) {
    std::vector<std::u32string> out;
    for (const auto& l : wrap(text, 0, width)) out.push_back(text.substr(l.start, l.length));
    return out;
}

}  // namespace

// --- UTF-8 -----------------------------------------------------------------

TEST(utf8_round_trip) {
    std::string s = "caf\xC3\xA9 \xE2\x80\x94 \xF0\x9F\x99\x82 64\xC2\xB0" "F";
    CHECK(to_utf8(from_utf8(s)) == s);
    CHECK(from_utf8(s).size() == 13);
}

TEST(utf8_stray_bytes_kept_as_latin1) {
    std::u32string t = from_utf8("a\xE9" "b");  // Latin-1 e-acute, not valid UTF-8
    CHECK(t.size() == 3);
    CHECK(t[1] == 0xE9);
}

// --- Word wrap ---------------------------------------------------------------

TEST(wrap_breaks_after_last_space_that_fits) {
    auto l = texts(U("the quick brown fox"), 10);
    CHECK(l.size() == 2);
    CHECK(l[0] == U("the quick "));
    CHECK(l[1] == U("brown fox"));
}

TEST(wrap_lets_spaces_hang_past_the_edge) {
    auto l = texts(U("abcde     fgh"), 5);
    CHECK(l.size() == 2);
    CHECK(l[0] == U("abcde     "));
    CHECK(l[1] == U("fgh"));
}

TEST(wrap_splits_a_word_longer_than_the_line) {
    auto l = texts(U("abcdefghij"), 4);
    CHECK(l.size() == 3);
    CHECK(l[0] == U("abcd"));
    CHECK(l[2] == U("ij"));
}

TEST(wrap_empty_paragraph_is_one_line) {
    auto l = wrap(U(""), 3, 10);
    CHECK(l.size() == 1);
    CHECK(l[0].length == 0 && l[0].last && l[0].para == 3);
}

TEST(wrap_exact_fit_is_one_line) {
    CHECK(texts(U("abcde"), 5).size() == 1);
}

// --- Layout and pages -------------------------------------------------------

TEST(page_setup_default_is_54_lines_of_65) {
    PageSetup p;
    CHECK(p.body_lines() == 54);
    CHECK(p.columns == 65);
}

TEST(pages_break_every_body_lines) {
    std::vector<std::u32string> paras(120, U("x"));
    Document d(paras);
    Layout l;
    PageSetup p;
    l.build(d, p);
    CHECK(l.pages() == 3);
    CHECK(l.page_of(53) == 1);
    CHECK(l.page_of(54) == 2);
    CHECK(l.line_on_page(54) == 1);
}

TEST(position_on_wrap_boundary_belongs_to_next_line) {
    Document d({U("the quick brown fox")});
    Layout l;
    PageSetup p;
    p.columns = 10;
    l.build(d, p);
    CHECK(l.line_of({0, 9}) == 0);
    CHECK(l.line_of({0, 10}) == 1);   // start of "brown"
    CHECK(l.line_of({0, 19}) == 1);   // paragraph end stays on the last line
    CHECK(l.column_of({0, 12}) == 2);
}

// --- Editing ----------------------------------------------------------------

TEST(typing_enter_and_backspace) {
    Editor e;
    e.type(U("hello"));
    e.enter();
    e.type(U("world"));
    CHECK(e.document().size() == 2);
    CHECK(e.modified());
    e.doc_start();
    e.down();
    e.line_start();
    e.backspace();  // joins the paragraphs
    CHECK(e.document().size() == 1);
    CHECK(e.document()[0] == U("helloworld"));
    CHECK(e.cursor() == (Position{0, 5}));
}

TEST(delete_at_paragraph_end_pulls_next_up) {
    Editor e;
    e.type(U("ab"));
    e.enter();
    e.type(U("cd"));
    e.doc_start();
    e.line_end();
    e.del();
    CHECK(e.document().size() == 1);
    CHECK(e.document()[0] == U("abcd"));
}

TEST(backspace_at_document_start_does_nothing) {
    Editor e;
    e.backspace();
    CHECK(!e.modified());
    CHECK(e.document().size() == 1);
}

TEST(up_and_down_keep_the_column) {
    Editor e;
    e.type(U("abcdefgh"));
    e.enter();
    e.type(U("ab"));
    e.enter();
    e.type(U("abcdefgh"));
    e.doc_start();
    for (int i = 0; i < 6; ++i) e.right();
    e.down();
    CHECK(e.cursor() == (Position{1, 2}));  // short line: clamped
    e.down();
    CHECK(e.cursor() == (Position{2, 6}));  // column 6 comes back
}

TEST(left_and_right_cross_paragraphs) {
    Editor e;
    e.type(U("ab"));
    e.enter();
    e.type(U("cd"));
    e.doc_start();
    e.line_end();
    e.right();
    CHECK(e.cursor() == (Position{1, 0}));
    e.left();
    CHECK(e.cursor() == (Position{0, 2}));
}

TEST(line_end_on_wrapped_line_stays_on_it) {
    Editor e;
    std::u32string word = U("word ");
    for (int i = 0; i < 20; ++i) e.type(word);  // 100 characters, wraps at 65
    e.doc_start();
    e.line_end();
    CHECK(e.line() == 0);
    CHECK(e.column() == 65);
}

TEST(status_numbers_are_one_based) {
    Editor e;
    CHECK(e.page_number() == 1);
    CHECK(e.line_on_page() == 1);
    CHECK(e.column() == 1);
}

// --- Plain text files -------------------------------------------------------

TEST(text_lines_become_paragraphs) {
    Document d = parse_text("one\r\ntwo\n\nfour\n");
    CHECK(d.size() == 4);
    CHECK(d[0] == U("one"));
    CHECK(d[2].empty());
    CHECK(format_text(d) == "one\ntwo\n\nfour\n");
}

TEST(text_tabs_and_form_feeds) {
    Document d = parse_text("a\tb\fc");
    CHECK(d[0] == U("a   bc"));
}

TEST(text_file_save_and_load) {
    auto path = std::filesystem::temp_directory_path() / "ep-test.txt";
    Editor e;
    e.type(U("Dear neighbor,"));
    e.enter();
    e.type(U("caf\xC3\xA9"));
    e.save(path.string(), Editor::format_for(path.string()));
    CHECK(!e.modified());
    Editor f;
    f.load(path.string());
    CHECK(f.document().size() == 2);
    CHECK(f.document()[1] == U("caf\xC3\xA9"));
    CHECK(!std::filesystem::exists(path.string() + ".ep-saving"));
    std::filesystem::remove(path);
}

TEST(load_missing_file_throws_and_keeps_document) {
    Editor e;
    e.type(U("keep me"));
    bool threw = false;
    try {
        e.load("/nonexistent/ep/file.txt");
    } catch (const std::exception&) {
        threw = true;
    }
    CHECK(threw);
    CHECK(e.document()[0] == U("keep me"));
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
    for (auto n : kWordSamples)
        if (!std::filesystem::exists(samples_dir() + "/" + n + ".DOC")) return false;
    for (auto n : kTextSamples)
        if (!std::filesystem::exists(samples_dir() + "/" + n + ".DOC")) return false;
    return true;
}
#define NEEDS_SAMPLES          \
    if (!have_samples()) {     \
        skipped = true;        \
        return;                \
    }

uint32_t fc_mac(const std::string& b) {
    return static_cast<unsigned char>(b[14]) | static_cast<unsigned char>(b[15]) << 8 |
           static_cast<unsigned char>(b[16]) << 16 | static_cast<uint32_t>(static_cast<unsigned char>(b[17])) << 24;
}

bool same(const Document& a, const Document& b) {
    if (a.size() != b.size()) return false;
    for (size_t p = 0; p < a.size(); ++p) {
        if (a[p] != b[p] || a.para_props(p) != b.para_props(p) || a.mark_props(p) != b.mark_props(p)) return false;
        for (size_t i = 0; i < a[p].size(); ++i)
            if (a.char_props(p, i) != b.char_props(p, i)) return false;
    }
    return true;
}

}  // namespace

TEST(dos_text_reads_as_code_page_437) {
    Document d = parse_text("\xC9\xCD\xBB caf\x82");   // box corner, line, corner; e-acute
    CHECK(d[0] == U"\u2554\u2550\u2557 caf\u00E9");
}

TEST(word_samples_are_recognised) {
    NEEDS_SAMPLES
    for (auto n : kWordSamples) CHECK(is_word_file(sample(n)));
    for (auto n : kTextSamples) CHECK(!is_word_file(sample(n)));
}

TEST(word_samples_open_with_all_their_text) {
    NEEDS_SAMPLES
    for (auto n : kWordSamples) {
        std::string b = sample(n);
        WordInfo info;
        Document d = parse_word(b, info);
        std::string_view text(b.data() + 128, fc_mac(b) - 128);
        size_t crlf = 0, ff = 0, chars = 0;
        for (size_t i = 0; i < text.size(); ++i) {
            if (text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n') ++crlf;
            if (text[i] == '\f') ++ff;
        }
        for (const auto& p : d.paragraphs()) chars += p.size();
        CHECK(d.size() == crlf + ff + 1);              // a paragraph per mark, plus the last
        CHECK(chars == text.size() - 2 * crlf);         // every other byte is a character
        if (d.size() != crlf + ff + 1) std::printf("  in %s\n", n);
    }
}

TEST(word_letter_has_its_formatting) {
    NEEDS_SAMPLES
    WordInfo info;
    Document d = parse_word(sample("LETTER"), info);
    CHECK(info.code_page == 437);
    CHECK(info.has_extras);   // summary info, not kept on save yet
    size_t fields = 0, formatted = 0;
    for (size_t p = 0; p < d.size(); ++p)
        for (size_t i = 0; i < d[p].size(); ++i) {
            if (is_special(d.char_props(p, i))) {
                ++fields;
                CHECK(d[p][i] == 2);   // the date field (libwps: 2 = current date)
            }
            if (!d.char_props(p, i).empty()) ++formatted;
        }
    CHECK(fields == 1);
    CHECK(formatted > 0);
}

TEST(word_code_page_850_sample) {
    NEEDS_SAMPLES
    WordInfo info;
    parse_word(sample("CHARTEST"), info);
    CHECK(info.code_page == 850);
}

TEST(word_saved_text_matches_word_byte_for_byte) {
    NEEDS_SAMPLES
    for (auto n : kWordSamples) {
        std::string b = sample(n);
        WordInfo info;
        Document d = parse_word(b, info);
        size_t lost = 0;
        std::string out = format_word(d, info, lost);
        CHECK(lost == 0);
        CHECK(out.size() % 128 == 0);
        CHECK(fc_mac(out) == fc_mac(b));
        CHECK(out.compare(128, fc_mac(b) - 128, b, 128, fc_mac(b) - 128) == 0);
        CHECK(out.compare(0x1E, 0x60 - 0x1E, b, 0x1E, 0x60 - 0x1E) == 0);   // style sheet name
        CHECK(out[0x74] == b[0x74] && out[0x7E] == b[0x7E]);                // version, code page
    }
}

TEST(word_saved_formatting_reads_back_the_same) {
    NEEDS_SAMPLES
    for (auto n : kWordSamples) {
        WordInfo info;
        Document d = parse_word(sample(n), info);
        size_t lost = 0;
        WordInfo again;
        Document back = parse_word(format_word(d, info, lost), again);
        CHECK(same(d, back));
        CHECK(!again.has_extras);
        if (!same(d, back)) std::printf("  in %s\n", n);
    }
}

TEST(word_last_paragraph_ends_one_past_the_text) {
    NEEDS_SAMPLES
    // Word's own files end the last paragraph's FOD at fcMac + 1; ours too.
    for (const std::string& b : {sample("LETTER"), [] {
             WordInfo i; size_t l;
             return format_word(parse_word(sample("LETTER"), i), i, l); }()}) {
        size_t pn_para = static_cast<unsigned char>(b[18]) | static_cast<unsigned char>(b[19]) << 8;
        size_t pn_fntb = static_cast<unsigned char>(b[20]) | static_cast<unsigned char>(b[21]) << 8;
        std::string_view last(b.data() + (pn_fntb - 1) * 128, 128);
        CHECK(pn_fntb > pn_para);
        size_t count = static_cast<unsigned char>(last[127]);
        size_t o = 4 + 6 * (count - 1);
        uint32_t lim = static_cast<unsigned char>(last[o]) | static_cast<unsigned char>(last[o + 1]) << 8;
        CHECK(lim == fc_mac(b) + 1);
    }
}

TEST(word_new_document_saves_and_reopens) {
    Editor e;
    e.type(U"Dear neighbor,");
    e.enter();
    e.type(U"caf\u00E9 \u2554\u2550\u2557");
    auto path = std::filesystem::temp_directory_path() / "ep-test.doc";
    CHECK(e.save(path.string(), Editor::format_for(path.string())).empty());
    CHECK(e.format() == Editor::Format::Word);
    std::string b = read_file(path.string());
    CHECK(is_word_file(b));
    CHECK(b[0x74] == 7);                          // version byte as Word 5.5 writes it
    CHECK(static_cast<unsigned char>(b[0x7E]) == 0xB5 && b[0x7F] == 1);   // code page 437
    Editor f;
    f.load(path.string());
    CHECK(f.format() == Editor::Format::Word);
    CHECK(f.document().size() == 2);
    CHECK(f.document()[1] == U"caf\u00E9 \u2554\u2550\u2557");
    std::filesystem::remove(path);
}

TEST(word_characters_outside_the_code_page_become_question_marks) {
    Document d({std::u32string(U"price \u20AC5")});   // euro sign: not in code page 437
    size_t lost = 0;
    WordInfo info;
    std::string b = format_word(d, info, lost);
    CHECK(lost == 1);
    WordInfo back;
    CHECK(parse_word(b, back)[0] == U"price ?5");
}

TEST(typed_text_takes_the_formatting_before_it) {
    NEEDS_SAMPLES
    WordInfo info;
    Document d = parse_word(sample("LETTER"), info);
    // Find a formatted character and type right after it.
    for (size_t p = 0; p < d.size(); ++p)
        for (size_t i = 0; i < d[p].size(); ++i)
            if (!d.char_props(p, i).empty() && !is_special(d.char_props(p, i))) {
                Props want = d.char_props(p, i);
                d.insert({p, i + 1}, U"xyz");
                CHECK(d.char_props(p, i + 1) == want && d.char_props(p, i + 3) == want);
                return;
            }
    CHECK(false);
}

TEST(joining_paragraphs_keeps_the_second_mark) {
    std::vector<ParagraphData> paras(2);
    paras[0].text = U"one";
    paras[0].pap = "A";
    paras[1].text = U"two";
    paras[1].pap = "B";
    Document d(std::move(paras));
    d.erase_before({1, 0});
    CHECK(d.size() == 1 && d[0] == U"onetwo" && d.para_props(0) == "B");
    d.split({0, 3});
    CHECK(d.para_props(0) == "B" && d.para_props(1) == "B");
}

TEST(new_line_character_breaks_the_line) {
    auto l = wrap(U"ab\vcd", 0, 40);
    CHECK(l.size() == 2);
    CHECK(l[0].length == 3 && !l[0].last);
    CHECK(l[1].start == 3 && l[1].last);
}

TEST(save_format_follows_the_name) {
    using F = Editor::Format;
    CHECK(Editor::format_for("a.doc") == F::Word);
    CHECK(Editor::format_for("A.DOC") == F::Word);
    CHECK(Editor::format_for("a.txt") == F::Text);
    CHECK(Editor::format_for("notes") == F::Text);
    CHECK(Editor::format_for("README.md") == F::Text);
    CHECK(Editor::format_for("dir.doc/notes") == F::Text);
}

TEST(save_writes_the_format_asked_even_against_the_name) {
    auto path = std::filesystem::temp_directory_path() / "ep-test.bak";
    Editor e;
    e.type(U"kept as Word");
    e.save(path.string(), Editor::Format::Word);
    CHECK(is_word_file(read_file(path.string())));
    Editor f;
    f.load(path.string());
    CHECK(f.format() == Editor::Format::Word);   // opening goes by contents, not name
    e.save(path.string(), Editor::Format::Text);
    CHECK(read_file(path.string()) == "kept as Word\n");
    std::filesystem::remove(path);
}

TEST(new_document_starts_as_word_and_named_one_follows_its_name) {
    Editor e;
    CHECK(e.format() == Editor::Format::Word);
    e.set_filename("notes.md");
    CHECK(e.format() == Editor::Format::Text);
    e.set_filename("LETTER.DOC");
    CHECK(e.format() == Editor::Format::Word);
}

TEST(damaged_word_files_fail_cleanly) {
    NEEDS_SAMPLES
    // Cut and corrupted copies of every sample must open or give an error,
    // never crash.
    size_t tried = 0;
    for (auto n : kWordSamples) {
        std::string good = sample(n);
        for (size_t cut = 128; cut < good.size(); cut += 61) {
            std::string b = good.substr(0, cut);
            try { WordInfo i; parse_word(b, i); } catch (const std::runtime_error&) {}
            ++tried;
        }
        for (size_t at = 0; at < good.size(); at += 7) {
            std::string b = good;
            b[at] = static_cast<char>(b[at] ^ 0xA5);
            try { WordInfo i; if (is_word_file(b)) parse_word(b, i); } catch (const std::runtime_error&) {}
            ++tried;
        }
    }
    CHECK(tried > 1000);
}

int main() {
    size_t skips = 0;
    for (const auto& t : registry()) {
        int before = failures;
        skipped = false;
        t.body();
        skips += skipped;
        std::printf("%s %s\n", failures != before ? "FAIL" : skipped ? "skip" : "ok  ", t.name);
    }
    std::printf("%zu tests, %d failures", registry().size(), failures);
    if (skips)
        std::printf(", %zu skipped: Word 5.5 samples not found in %s (see tests/samples/word55/README.md)",
                    skips, samples_dir().c_str());
    std::printf("\n");
    return failures ? 1 : 0;
}
