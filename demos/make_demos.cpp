// Writes the demo documents in this folder. They are Electric Platen's own: people can open
// them to see what the program does, and the tests check every one (tests/demo_tests.cpp).
// To change a demo, change it here and run make_demos (see README.md in this folder).
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "core/character.hpp"
#include "core/document.hpp"
#include "core/editor.hpp"
#include "core/textio.hpp"
#include "core/formatting.hpp"
#include "core/worddoc.hpp"
#include "core/style_sheet.hpp"

namespace {
using namespace ep;

constexpr int kInch = 1440;   // Word measures in twips, 1440 to an inch

// One change to the characters' look, such as {CharacterField::Bold, 1}.
struct Look { CharacterField field; int value = 1; };
const Look kBold{CharacterField::Bold}, kItalic{CharacterField::Italic}, kUnderline{CharacterField::Underline},
    kDoubleUnderline{CharacterField::DoubleUnderline}, kStrike{CharacterField::Strike}, kHidden{CharacterField::Hidden},
    kSmallCapitals{CharacterField::SmallCapitals}, kCapitals{CharacterField::Capitals},
    kRaised{CharacterField::Baseline, 6}, kLowered{CharacterField::Baseline, -6};
Look points(int size) { return {CharacterField::Size, size * 2}; }

// The fields Word fills in by itself. They are stored as these characters with a mark.
constexpr char32_t kPageNumber = 1, kDate = 2;

// Where a tab stop stands, and what kind it is.
struct Tab {
    enum Kind { Left, Center, Right, Decimal, Bar };
    enum Leader { None, Dots, Hyphens, Line };
    int position; Kind kind = Left; Leader leader = None;
};

// One paragraph, put together piece by piece.
class Paragraph {
public:
    enum Alignment { Left, Center, Right, Justified };
    Paragraph() = default;
    explicit Paragraph(std::u32string_view text, std::vector<Look> looks = {}) { add(text, looks); }

    Paragraph& add(std::u32string_view text, const std::vector<Look>& looks = {}) {
        FormatBytes format;
        for (const auto& look : looks) format = character_change(format, look.field, look.value);
        data_.text += text;
        data_.char_formats.resize(data_.text.size(), format);
        return *this;
    }
    // A field shows the date, page or note number instead of its character.
    Paragraph& field(char32_t kind, const std::vector<Look>& looks = {}) {
        add(std::u32string(1, kind), looks);
        auto& format = data_.char_formats.back();
        if (format.size() < 4) format.resize(4, '\0');
        // Bytes left out mean the default, but a zero size would not: write 12 point out.
        if (!format[2]) format[2] = 24;
        constexpr int field_mark = 64;
        format[3] = static_cast<char>(format[3] | field_mark);
        return *this;
    }
    Paragraph& align(Alignment alignment) { byte(1, alignment); return *this; }
    // Indents of the paragraph and, on top of the left one, of its first line.
    Paragraph& indent(int left, int right = 0, int first = 0) { word(4, right); word(6, left); word(8, first); return *this; }
    Paragraph& lines(int spacing) { word(10, spacing); return *this; }
    Paragraph& space(int before, int after) { word(12, before); word(14, after); return *this; }
    // A frame all round. Styles: 0 single, 1 bold, 2 double, 3 thick.
    Paragraph& box(int style) { byte(16, (data(16) & 15) | 1 << 4 | style << 6); return *this; }
    // Lines at chosen sides: 1 left, 2 right, 4 above, 8 below.
    Paragraph& rules(int sides, int style) { byte(16, (data(16) & 15) | 2 << 4 | style << 6); byte(17, sides); return *this; }
    Paragraph& shade(int percent) { byte(18, percent); return *this; }
    // Print at the top or bottom of every page instead of here.
    Paragraph& header() { byte(1, data(1) | 32); byte(16, data(16) | 2 | 4); return *this; }
    Paragraph& footer() { byte(1, data(1) | 32); byte(16, data(16) | 1 | 2 | 4 | 8); return *this; }
    Paragraph& tabs(const std::vector<Tab>& stops) {
        size_t place = 22;
        for (const auto& stop : stops) {
            word(place, stop.position);
            byte(place + 2, stop.kind | stop.leader << 3);
            byte(place + 3, 0);
            place += 4;
        }
        word(place, 0);   // ends the list
        return *this;
    }
    // Attach a named place or a note to where the text now ends.
    Paragraph& anchor(Anchor::Kind kind, const std::string& name = "") {
        Anchor place;
        place.kind = kind;
        place.offset = data_.text.size();
        place.name = name;
        data_.anchors.push_back(place);
        return *this;
    }
    // A footnote's number in the text. Its words follow at the end of the document.
    Paragraph& note() { anchor(Anchor::NoteReference); return field(kNoteNumber, {kRaised}); }
    // An annotation's number and its writer's mark.
    Paragraph& annotation(const std::u32string& mark) { anchor(Anchor::NoteReference); return field(kAnnotationNumber, {kRaised}).add(mark, {kRaised}); }
    // The end of a section, and what to do next is up to that section's properties.
    Paragraph& end_section(size_t section) { data_.text += kFirstSectionBreak + static_cast<char32_t>(section); data_.char_formats.emplace_back(); return *this; }
    Paragraph& end_page() { return add(std::u32string(1, kPageBreak)); }

    const ParagraphData& result() const { return data_; }

private:
    unsigned data(size_t place) const { return place < data_.para_format.size() ? static_cast<unsigned char>(data_.para_format[place]) : 0; }
    void byte(size_t place, int value) {
        // Everything before the last byte written is written too; the default line spacing is one line.
        const size_t old_size = data_.para_format.size();
        if (old_size <= place) data_.para_format.resize(place + 1, '\0');
        constexpr size_t spacing = 10;
        if (old_size <= spacing && place > spacing) data_.para_format[spacing] = static_cast<char>(240);
        data_.para_format[place] = static_cast<char>(value);
    }
    void word(size_t place, int value) {
        byte(place, value & 255);
        byte(place + 1, value >> 8 & 255);
    }
    ParagraphData data_;
};
using Paragraphs = std::vector<Paragraph>;

// A Letter page with 1 inch margins, in newspaper columns if wanted.
SectionProperties page(unsigned columns = 1, bool same_page = false) {
    constexpr int text_width = 6 * kInch + kInch / 2, gap = kInch / 4;
    SectionProperties section;
    section.left_margin = kInch;
    section.columns = columns;
    if (columns > 1) section.column_spacing = gap;
    section.column_width = static_cast<uint16_t>((text_width - gap * (static_cast<int>(columns) - 1)) / static_cast<int>(columns));
    section.break_kind = same_page ? 0 : 2;
    return section;
}

// The same page with its number at the bottom, in the center.
SectionProperties numbered_page() {
    PageNumberPatch numbers;
    numbers[static_cast<size_t>(PageNumberField::Place)] = 2;
    numbers[static_cast<size_t>(PageNumberField::Alignment)] = 2;
    return page_numbers_change(page(), numbers);
}

void save(const std::string& folder, const std::string& name, const std::string& title, const Document& document) {
    WordInfo info;
    info.has_summary = true;
    info.title = title;
    info.author = "Electric Platen";
    info.creation_date = info.revision_date = "12/24/26";
    info.creation_century = info.revision_century = 1;
    size_t unencodable = 0;
    const auto bytes = format_word(document, info, unencodable);
    if (unencodable) throw std::runtime_error(name + " has characters Word can't store");
    write_file(folder + "/" + name, bytes);
}

void save(const std::string& folder, const std::string& name, const std::string& title, const Paragraphs& paragraphs,
          std::vector<SectionProperties> sections = {page()}) {
    std::vector<ParagraphData> data;
    for (const auto& paragraph : paragraphs) data.push_back(paragraph.result());
    Document document(data);
    // The last section has no break of its own.
    document.final_section = sections.back();
    document.has_section_table = document.has_final_section = true;
    document.set_section_formats(sections);
    save(folder, name, title, document);
}

void letter(const std::string& folder) {
    const int middle = 3 * kInch + kInch / 2;
    save(folder, "LETTER.DOC", "A business letter", {
        Paragraph(U"The Ribbon & Reel Company", {kBold, points(18)}).align(Paragraph::Center),
        Paragraph(U"12 Carriage Lane, Typeville", {kItalic}).align(Paragraph::Center).rules(8, 0).space(0, 240),
        Paragraph().field(kDate).indent(middle).space(0, 240),
        Paragraph(U"Ms. A. Spacebar"), Paragraph(U"Platen Repairs"), Paragraph(U"7 Margin Street").space(0, 240),
        Paragraph(U"Dear Ms. Spacebar,").space(0, 240),
        Paragraph(U"Thank you for restoring our office typewriter. The carriage glides, the bell rings at the right moment, and "
                  U"even the letter ").add(U"e", {kBold}).add(U" stands straight again.").align(Paragraph::Justified).space(0, 240),
        Paragraph(U"We enclose three more machines for your attention. The enclosed list describes what each one needs. ")
            .add(U"Please telephone before you begin", {kUnderline}).add(U" if any repair costs more than the machine is worth.")
            .align(Paragraph::Justified).space(0, 240),
        Paragraph(U"Yours sincerely,").indent(middle).space(0, 720),
        Paragraph(U"T. Bell").indent(middle), Paragraph(U"Office Manager", {kItalic}).indent(middle).space(0, 240),
        Paragraph(U"Enclosure: list of machines", {points(10)}),
    });
}

void characters(const std::string& folder) {
    const std::vector<Tab> examples{{2 * kInch + kInch / 2}};
    const auto example = [&](std::u32string_view name, std::u32string_view text, const std::vector<Look>& looks) {
        return Paragraph(name).add(U"\t").add(text, looks).tabs(examples);
    };
    save(folder, "CHARACTR.DOC", "Character formatting", {
        Paragraph(U"Character Formatting", {kBold, points(18)}).space(0, 120),
        Paragraph(U"Put the cursor on any example: the ribbon shows its size and lights B, I or U. What a text screen "
                  U"can't draw, it shows in a color.").space(0, 240),
        example(U"Bold", U"strikes twice", {kBold}), example(U"Italic", U"leans a little", {kItalic}),
        example(U"Underline", U"draws a line", {kUnderline}), example(U"Double underline", U"draws two", {kDoubleUnderline}),
        example(U"Strikethrough", U"changed its mind", {kStrike}), example(U"Small capitals", U"Quiet Authority", {kSmallCapitals}),
        example(U"All capitals", U"stored in lower case", {kCapitals}), example(U"Hidden", U"not meant for print", {kHidden}),
        Paragraph(U"Raised and lowered\tE = mc", {}).add(U"2", {kRaised}).add(U" and H").add(U"2", {kLowered}).add(U"O").tabs(examples).space(0, 240),
        Paragraph(U"Together", {kBold}).space(0, 120),
        example(U"Bold italic", U"both at once", {kBold, kItalic}), example(U"Bold underlined", U"for emphasis", {kBold, kUnderline}),
        example(U"Everything", U"please don't", {kBold, kItalic, kUnderline}).space(0, 240),
        Paragraph(U"Sizes", {kBold}).space(0, 120),
        example(U"8 point", U"the small print", {points(8)}), example(U"12 point", U"ordinary text", {}),
        example(U"14 point", U"a heading", {points(14)}), example(U"24 point", U"a title", {points(24)}),
        example(U"72 point", U"a poster", {points(72)}).space(0, 240),
        Paragraph(U"Characters beyond the keyboard: é ñ ü ß £ ¥ ½ ¼ ° ± ÷ « » π Σ √ ≈"),
    });
}

void paragraphs(const std::string& folder) {
    const std::u32string_view words = U"The quick brown fox jumps over the lazy dog, returns the carriage, and jumps back again "
                                      U"before the bell has stopped ringing.";
    const auto heading = [](std::u32string_view text) { return Paragraph(text, {kBold}).space(240, 60); };
    save(folder, "PARAGRAF.DOC", "Paragraph formatting", {
        Paragraph(U"Paragraph Formatting", {kBold, points(18)}),
        heading(U"Alignment"),
        Paragraph(U"Left"), Paragraph(U"Centered").align(Paragraph::Center), Paragraph(U"Right").align(Paragraph::Right),
        Paragraph(words).align(Paragraph::Justified),
        heading(U"Indents"),
        Paragraph(words).indent(0, 0, kInch / 2), Paragraph(words).indent(kInch, kInch).space(120, 0),
        Paragraph(U"1.\tA hanging indent keeps the number out in the margin and lines the words up under each other, however many lines "
                  U"they need.").indent(kInch / 2, 0, -kInch / 2).tabs({{kInch / 2}}).space(120, 0),
        heading(U"Spacing"),
        Paragraph(words).lines(480),
        heading(U"Borders"),
        Paragraph(U"A single box").box(0).space(0, 120), Paragraph(U"A double box").box(2).align(Paragraph::Center).space(0, 120),
        Paragraph(U"Lines above and below only").rules(4 | 8, 0).space(0, 120), Paragraph(U"A line at the left").rules(1, 0),
        heading(U"Shading"),
        Paragraph(U"10 percent").shade(10), Paragraph(U"30 percent").shade(30), Paragraph(U"60 percent").shade(60),
        Paragraph(U"Boxed and shaded", {kBold}).box(0).shade(20).align(Paragraph::Center).space(120, 0),
    }, {numbered_page()});
}

void invoice(const std::string& folder) {
    const std::vector<Tab> columns{{kInch / 2}, {4 * kInch + kInch / 2, Tab::Right}, {6 * kInch, Tab::Decimal}};
    const auto item = [&](std::u32string_view text) { return Paragraph(text).tabs(columns); };
    const std::vector<Tab> dots{{6 * kInch + kInch / 2, Tab::Right, Tab::Dots}};
    save(folder, "INVOICE.DOC", "Tabs in an invoice", {
        Paragraph(U"INVOICE", {kBold, points(24)}).align(Paragraph::Right),
        Paragraph(U"Platen Repairs\t").add(U"No. 1955", {kBold}).tabs({{6 * kInch + kInch / 2, Tab::Right}}),
        Paragraph(U"7 Margin Street\t").field(kDate).tabs({{6 * kInch + kInch / 2, Tab::Right}}).space(0, 240),
        Paragraph(U"Qty\tWork\tHours\tPrice", {kBold}).tabs({{kInch / 2}, {4 * kInch + kInch / 2, Tab::Right}, {6 * kInch, Tab::Center}}).rules(8, 0),
        item(U"3\tCleaning and oiling\t1.5\t45.00"), item(U"1\tNew platen, recovered\t4\t120.00"),
        item(U"12\tType slugs, straightened\t2\t60.5"), item(U"1\tBell\t0.25\t7.75").rules(8, 0),
        item(U"\tTotal\t\t233.25").space(0, 480),
        Paragraph(U"What each machine needs", {kBold}).space(0, 120),
        Paragraph(U"Desk model, 1948\tnew ribbon").tabs(dots), Paragraph(U"Portable, 1955\tcarriage spring").tabs(dots),
        Paragraph(U"Electric, 1961\tdrive belt").tabs(dots).space(0, 240),
        Paragraph(U"The ruler (View > Ruler) shows the tab stops of the line you are on. Prices line up on their decimal point.", {kItalic}),
    });
}

void newsletter(const std::string& folder) {
    const auto headline = [](std::u32string_view text) { return Paragraph(text, {kBold}).align(Paragraph::Center).space(120, 120); };
    const auto story = [](std::u32string_view text) { return Paragraph(text).indent(0, 0, kInch / 5); };
    Paragraph picture;
    picture.add(U".G.", {kHidden}).add(U"TYPEWRTR.SCR;2\";1.25\";Capture").align(Paragraph::Center).box(0);
    save(folder, "NEWSLET.DOC", "A newsletter in columns", {
        Paragraph(U"The Carriage Return", {kBold, points(36)}).align(Paragraph::Center).box(2).shade(10),
        Paragraph(U"News for people who like the sound of keys", {kItalic}).align(Paragraph::Center).space(120, 120).end_section(0),
        headline(U"Bell Rings Again"),
        story(U"Members gathered on Saturday to hear a restored desk model ring its bell for the first time in forty years. It rang "
              U"at the end of the line, exactly as intended, and there was applause."),
        story(U"\"You forget how much a typewriter tells you,\" said the owner. \"A screen never warns you that the margin is coming.\""),
        headline(U"Ribbon Exchange"),
        story(U"Bring your empty spools to the next meeting. Black, blue, and the two-color kind are all welcome. Please label "
              U"the wide ones."),
        picture,
        headline(U"Letters"),
        story(U"A reader asks which finger belongs on the space bar. The committee has discussed this for an hour and recommends the "
              U"nearest one."),
        headline(U"Next Meeting"),
        story(U"The first Tuesday of the month, upstairs. Coffee is served. Correction fluid is not."),
        Paragraph().end_section(1),
        Paragraph(U"The Carriage Return is made with Electric Platen. Press Ctrl+L to switch between Draft, one long column, and Layout, "
                  U"the page as it prints.", {points(10)}).align(Paragraph::Center).rules(4, 0),
    }, {page(1, false), page(3, true), page(1, true)});
}

void report(const std::string& folder) {
    const auto heading = [](std::u32string_view text) { return Paragraph(text, {kBold, points(14)}).space(240, 120); };
    const auto body = [](std::u32string_view text) { return Paragraph(text).align(Paragraph::Justified).space(0, 120); };
    // A note starts with its number and is tied to the matching number in the text.
    const auto note = [](std::u32string_view text) { return Paragraph().anchor(Anchor::NoteText).field(kNoteNumber, {kRaised}).add(U" ").add(text); };
    save(folder, "REPORT.DOC", "A report with notes, header and footer", {
        Paragraph(U"A Short History of the Platen\t", {kItalic}).add(U"Page ").field(kPageNumber).tabs({{6 * kInch + kInch / 2, Tab::Right}}).rules(8, 0).header(),
        Paragraph(U"Electric Platen demo document", {points(10)}).align(Paragraph::Center).footer(),
        Paragraph(U"A Short History of the Platen", {kBold, points(24)}).align(Paragraph::Center).space(1440, 240),
        Paragraph(U"by the demo department", {kItalic}).align(Paragraph::Center).space(0, 480),
        Paragraph(U"This report shows footnotes, bookmarks, page breaks, and a header and footer.").align(Paragraph::Center).end_page(),
        heading(U"1. What It Is"),
        body(U"The platen is the roller of a typewriter. The paper wraps around it, and every key strikes against it.").note()
            .add(U" It also turns the paper up, one line at a time."),
        body(U"A ").anchor(Anchor::BookmarkStart, "platen").add(U"good platen", {kItalic}).anchor(Anchor::BookmarkEnd, "platen")
            .add(U" is firm but not hard. When the rubber ages it goes smooth, and the paper slips.").note(),
        heading(U"2. How It Became Electric"),
        body(U"Electric machines moved the carriage with a motor. The typist only had to touch a key, and Return became a key as well "
             U"instead of a lever at the left."),
        body(U"Printers kept the platen long after typewriters lost it. A dot matrix printer still pulls its paper around one.").note()
            .add(U"").end_page(),
        heading(U"3. Where It Is Now"),
        body(U"This program is named after it. The words go on a screen first, but they are meant for paper in the end.").annotation(U"EP"),
        note(U"This is why typing with no paper in the machine is bad for it."),
        note(U"Fine sandpaper helps for a while. So does a new platen."),
        note(U"With tractor feed, the pins do the pulling and the platen only supports the paper."),
        Paragraph().anchor(Anchor::NoteText).field(kAnnotationNumber, {kRaised}).add(U"EP", {kRaised})
            .add(U", 12/24/2026 This is an annotation: a remark that shows who made it."),
    });
}

// The newsletter's picture: a typewriter in one color, stored as Word 5.5's own screen
// captures are, which are PCX files with a different first byte and version.
void picture(const std::string& folder) {
    constexpr int width = 320, height = 200, row_bytes = width / 8;
    std::vector<std::string> rows(height, std::string(row_bytes, '\xff'));   // white
    const auto dot = [&](int column, int row, bool black) {
        char& eight = rows[static_cast<size_t>(row)][static_cast<size_t>(column / 8)];
        const int mask = 128 >> column % 8;
        eight = static_cast<char>(black ? eight & ~mask : eight | mask);
    };
    const auto block = [&](int left, int top, int right, int bottom, bool black) {
        for (int row = top; row < bottom; ++row) for (int column = left; column < right; ++column) dot(column, row, black);
    };
    block(100, 8, 220, 80, true); block(103, 11, 217, 80, false);              // the paper
    for (int line = 0; line < 5; ++line) block(116, 22 + line * 10, 204 - line % 2 * 24, 25 + line * 10, true);
    block(40, 72, 280, 94, true); block(24, 78, 40, 88, true); block(280, 78, 296, 88, true);   // the platen and its knobs
    block(48, 80, 272, 83, false);                                             // light on the roller
    for (int row = 94; row < 186; ++row) {                                     // the body widens towards the keys
        const int spread = (row - 94) / 3;
        block(70 - spread, row, 250 + spread, row + 1, true);
    }
    for (int line = 0; line < 4; ++line)                                       // the keys
        for (int key = 0; key < 10; ++key) block(68 + key * 18 + line * 2, 112 + line * 14, 80 + key * 18 + line * 2, 121 + line * 14, false);
    block(100, 170, 220, 178, false);                                          // the space bar

    std::string bytes(128, '\0');
    const auto word = [&](size_t place, int value) { bytes[place] = static_cast<char>(value & 255); bytes[place + 1] = static_cast<char>(value >> 8); };
    bytes[0] = static_cast<char>(205); bytes[1] = 5; bytes[2] = 1; bytes[3] = 1;   // a capture, version 5, packed, 1 bit a dot
    word(8, width - 1); word(10, height - 1); word(12, width); word(14, height);
    bytes[65] = 1;
    word(66, row_bytes);
    for (const auto& row : rows)
        for (size_t start = 0; start < row.size();) {
            size_t end = start;
            while (end < row.size() && row[end] == row[start] && end - start < 63) ++end;
            // A byte of 192 or more always needs a count in front, even a count of one.
            if (end - start > 1 || static_cast<unsigned char>(row[start]) >= 192) bytes += static_cast<char>(192 + (end - start));
            bytes += row[start];
            start = end;
        }
    write_file(folder + "/TYPEWRTR.SCR", bytes);
}

// A small handbook with a table of contents and an index. It is typed and marked with the
// program's own commands, so the lists are what a person would get.
void handbook(const std::string& folder) {
    Editor editor;
    const auto heading = [&](const std::u32string& words, size_t level) {
        editor.format_character(CharacterField::Bold, 1);
        editor.type(words);
        editor.set_heading_level(level);
        editor.place_cursor(editor.document().end());
        editor.enter();
        editor.format_character(CharacterField::Bold, 0);
    };
    // Words between stars are marked for the index; with a slash, the main entry comes first.
    const auto body = [&](const std::u32string& text) {
        for (size_t start = 0; start < text.size();) {
            const size_t star = std::min(text.find(U'*', start), text.size());
            editor.type(text.substr(start, star - start));
            if (star == text.size()) break;
            const size_t end = text.find(U'*', star + 1), slash = text.find(U'/', star);
            const bool below = slash < end;
            const std::u32string words = text.substr(below ? slash + 1 : star + 1, end - (below ? slash : star) - 1);
            editor.mark_index_entry(words, below ? text.substr(star + 1, slash - star - 1) : U"");
            editor.type(words);
            start = end + 1;
        }
        editor.enter();
        editor.enter();
    };
    const auto new_page = [&] { editor.insert_break(BreakKind::Page); };
    editor.format_character(CharacterField::Bold, 1);
    editor.type(U"The Typewriter Handbook");
    editor.format_character(CharacterField::Bold, 0);
    editor.enter();
    editor.type(U"Electric Platen demo document");
    editor.enter();
    editor.enter();
    const size_t contents = editor.cursor().paragraph;
    new_page();
    heading(U"Getting Started", 1);
    body(U"Set the machine on a firm table. Feed the paper behind the *platen* and turn the *knobs/left knob* until the top edge shows.");
    heading(U"Margins", 2);
    body(U"The *margin stops* sit above the keys. Slide them to where the lines should begin and end. A *bell* rings near the end of a line.");
    new_page();
    heading(U"Typing", 1);
    body(U"Strike the keys evenly. Two *type bars* that rise together will jam; part them by hand.");
    heading(U"Carriage Return", 2);
    body(U"When the *bell* rings, finish the word and push the *carriage* lever. It turns the *platen* by one line.");
    new_page();
    heading(U"Care", 1);
    body(U"Brush the *type bars* every week. Wipe the *platen* with a little alcohol, never with oil. Tighten a loose *knobs/right knob* before it falls off.");
    PageNumberPatch numbers;
    numbers[static_cast<size_t>(PageNumberField::Place)] = 2;
    constexpr int centered = 2;
    numbers[static_cast<size_t>(PageNumberField::Alignment)] = centered;
    editor.format_page_numbers(numbers);
    ListLook look;
    editor.make_list(ListKind::Index, look);
    look.numbers = ListLook::Dotted;
    look.indent = 576;
    look.at_end = false;
    editor.place_cursor({contents, 0});
    editor.make_list(ListKind::Contents, look);
    save(folder, "HANDBOOK.DOC", "Table of contents and index", editor.document());
}
// Our own sheet demonstrates inherited letters and one-byte references without borrowed records.
void styles(const std::string& folder) {
    StyleSheet sheet;
    sheet.info.author = "Electric Platen";
    auto normal = paragraph_change({}, ParagraphField::After, 240);
    auto title = paragraph_change({}, ParagraphField::Alignment, 1);
    title = paragraph_change(title, ParagraphField::After, 480);
    sheet.styles.push_back({30, "N", U"Body text", {}, normal});
    sheet.styles.push_back({88, "H1", U"Centered bold title", character_change({}, CharacterField::Bold, 1), title});
    sheet.styles.push_back({1, "EM", U"Italic emphasis", character_change({}, CharacterField::Italic, 1), {}});
    write_file(folder + "/PLATEN.STY", format_style_sheet(sheet));
    ParagraphData heading{U"A sheet of our own", {}, {}, FormatBytes("\xB1", 1)};
    ParagraphData body{U"The title gets its centering and bold letters from PLATEN.STY. This paragraph uses its Normal style. Try Format > Apply Style: type H1, then Enter. Undo returns the paragraph to Normal. Record Style captures formatting without applying it; save the sheet when prompted. Attach Style Sheet can detach and reattach PLATEN.STY.", {}, {}, {}};
    ParagraphData emphasis{U"These words use a character style. The document keeps only the reference.", {}, {}, {}};
    emphasis.char_formats.assign(emphasis.text.size(), FormatBytes("\x03", 1));
    WordInfo information;
    information.style_sheet_name = "PLATEN.STY";
    information.has_summary = true;
    information.title = "A sheet of our own";
    information.author = "Electric Platen";
    size_t lost = 0;
    write_file(folder + "/STYLES.DOC", format_word(Document(std::vector<ParagraphData>{heading, body, emphasis}), information, lost));
    if (lost) throw std::runtime_error("Style demo has characters Word cannot store");
}
}  // namespace

int main(int count, char** arguments) {
    if (count != 2) { std::cerr << "Usage: make_demos FOLDER\n"; return 2; }
    try {
        for (const auto make : {letter, characters, paragraphs, invoice, newsletter, report, handbook, picture, styles}) make(arguments[1]);
        std::cout << "Demo documents written to " << arguments[1] << "\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << "\n"; return 1; }
}
