// The demo documents people open must keep working: each is opened, looked at, edited and saved.
#include <algorithm>
#include <functional>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

#include "core/entries.hpp"
#include "core/character.hpp"
#include "core/editor.hpp"
#include "core/page_view.hpp"
#include "core/textio.hpp"
#include "core/worddoc.hpp"

using namespace ep;

namespace {
int checks = 0;
void require(bool condition, const std::string& reason) {
    ++checks;
    if (!condition) throw std::runtime_error(reason);
}

const std::vector<std::string> kDemos = {"LETTER", "CHARACTR", "PARAGRAF", "INVOICE", "NEWSLET", "REPORT", "HANDBOOK"};
std::string path_of(const std::string& name) { return std::string(EP_DEMOS) + "/" + name + ".DOC"; }

struct Demo { Document document; WordInfo info; std::string bytes; };
Demo open(const std::string& name) {
    Demo demo;
    demo.bytes = read_file(path_of(name));
    demo.document = parse_word(demo.bytes, demo.info);
    return demo;
}

// How many paragraphs have a property.
size_t paragraphs_with(const Document& document, const std::function<bool(const ParagraphLayout&)>& property) {
    size_t count = 0;
    for (size_t paragraph = 0; paragraph < document.size(); ++paragraph)
        count += property(paragraph_layout(document.para_format(paragraph)));
    return count;
}
// How many characters have an attribute at this value.
size_t characters_with(const Document& document, CharacterField field, int value) {
    size_t count = 0;
    for (size_t paragraph = 0; paragraph < document.size(); ++paragraph)
        for (size_t offset = 0; offset < document[paragraph].size(); ++offset)
            count += character_value(document.char_format(paragraph, offset), field) == value;
    return count;
}
size_t anchors_of(const Document& document, Anchor::Kind kind) {
    size_t count = 0;
    for (size_t paragraph = 0; paragraph < document.size(); ++paragraph)
        for (const auto& anchor : document.anchors(paragraph)) count += anchor.kind == kind;
    return count;
}
size_t count_of(const Document& document, char32_t character) {
    size_t count = 0;
    for (size_t paragraph = 0; paragraph < document.size(); ++paragraph)
        for (char32_t each : document[paragraph]) count += each == character;
    return count;
}

// The text without its division into paragraphs. Section breaks are numbered differently in each document.
std::u32string all_text(const Document& document) {
    std::u32string text;
    for (size_t paragraph = 0; paragraph < document.size(); ++paragraph)
        for (char32_t character : document[paragraph]) text += stored_char(character);
    return text;
}

// Nothing in a demo may be unknown to us, and saving it unchanged gives the same file.
void open_and_save() {
    for (const auto& name : kDemos) {
        const auto demo = open(name);
        require(demo.info.not_understood.empty(), name + " is understood completely");
        size_t unencodable = 0;
        require(format_word(demo.document, demo.info, unencodable) == demo.bytes, name + " saves as it was");
        require(!unencodable, name + " loses no characters");
        require(demo.info.author == "Electric Platen" && !demo.info.title.empty(), name + " says what it is");
    }
}

// Each demo still shows what it is there to show.
void features() {
    const auto characters = open("CHARACTR").document;
    for (auto field : {CharacterField::Bold, CharacterField::Italic, CharacterField::Underline, CharacterField::DoubleUnderline,
                       CharacterField::Strike, CharacterField::Capitals, CharacterField::SmallCapitals, CharacterField::Hidden})
        require(characters_with(characters, field, 1) > 0, "CHARACTR shows every kind of character formatting");
    for (int half_points : {16, 24, 28, 48, 144})
        require(characters_with(characters, CharacterField::Size, half_points) > 0, "CHARACTR shows sizes");
    require(characters_with(characters, CharacterField::Baseline, 6) && characters_with(characters, CharacterField::Baseline, -6),
            "CHARACTR shows raised and lowered text");

    const auto paragraphs = open("PARAGRAF").document;
    for (int alignment = 0; alignment < 4; ++alignment)
        require(paragraphs_with(paragraphs, [&](const auto& look) { return static_cast<int>(look.alignment) == alignment; }) > 0,
                "PARAGRAF shows every alignment");
    require(paragraphs_with(paragraphs, [](const auto& look) { return look.first < 0 && look.left > 0; }), "PARAGRAF has a hanging indent");
    require(paragraphs_with(paragraphs, [](const auto& look) { return look.spacing == 480; }), "PARAGRAF has double spacing");
    require(paragraphs_with(paragraphs, [](const auto& look) { return look.border_type == ParagraphLayout::BoxBorder; }) == 3 &&
            paragraphs_with(paragraphs, [](const auto& look) { return look.border_type == ParagraphLayout::SideBorders; }) == 2,
            "PARAGRAF has borders");
    require(paragraphs_with(paragraphs, [](const auto& look) { return look.shading > 0; }) == 4, "PARAGRAF has shading");

    const auto invoice = open("INVOICE").document;
    for (unsigned kind : {0U, 1U, 2U, 3U})
        require(paragraphs_with(invoice, [&](const auto& look) {
            return std::any_of(look.tabs.begin(), look.tabs.end(), [&](const auto& stop) { return stop.kind == kind; });
        }) > 0, "INVOICE uses left, center, right and decimal tab stops");
    require(paragraphs_with(invoice, [](const auto& look) { return !look.tabs.empty() && look.tabs[0].leader == 1; }) == 3, "INVOICE has dot leaders");

    const auto newsletter = open("NEWSLET").document;
    size_t pictures = 0, sections = 0;
    for (size_t paragraph = 0; paragraph < newsletter.size(); ++paragraph) {
        pictures += picture_place(newsletter, paragraph).has_value();
        sections += newsletter.section_breaks(paragraph);
    }
    require(pictures == 1 && sections == 2, "NEWSLET has a picture and three sections");

    const auto handbook = open("HANDBOOK").document;
    require(marked_entries(handbook, ListKind::Contents).size() == 5 && marked_entries(handbook, ListKind::Index).size() == 11, "HANDBOOK has headings and index entries");
    const auto contents = list_place(handbook, ListKind::Contents), index = list_place(handbook, ListKind::Index);
    require(contents && index && contents->first < index->first, "HANDBOOK begins with its contents and ends with its index");
    require(handbook[contents->first + 3] == U"Typing\t3" && handbook[index->first + 7] == U"Platen\t2, 3, 4", "HANDBOOK lists the right pages");
    const auto report = open("REPORT").document;
    require(anchors_of(report, Anchor::NoteReference) == 4 && anchors_of(report, Anchor::NoteText) == 4 && count_of(report, kAnnotationNumber) == 2, "REPORT has three footnotes and an annotation");
    require(anchors_of(report, Anchor::BookmarkStart) == 1 && anchors_of(report, Anchor::BookmarkEnd) == 1, "REPORT has a bookmark");
    require(count_of(report, kPageBreak) == 2, "REPORT has page breaks");
}

// All the newsletter's sections share the first page in Layout: a break's own paragraph must
// not leave blank rows behind it that start a page (its space after once did).
void newsletter_fits_one_page() {
    Editor editor;
    editor.load(path_of("NEWSLET"));
    editor.view_width(84);
    PageView pages;
    while (!pages.settle_some(editor.document(), editor.layout())) {}
    require(pages.known_pages() == 1, "NEWSLET is one page in Layout");
    const Layout& layout = editor.layout();
    for (size_t line = 1; line < layout.line_count(); ++line)
        require(!layout.line(line - 1).break_rule || layout.line(line - 1).paragraph != layout.line(line).paragraph,
                "nothing of a paragraph follows the break that ends it");
}

// REPORT already contains both kinds; they repeat outside its body in Layout.
void report_running_text() {
    Editor editor;
    editor.load(path_of("REPORT"));
    editor.view_width(76);
    auto& pages = editor.page_view();
    const auto first = pages.at_row(0, editor.document(), editor.layout());
    require(first.running.size() == 1 && editor.layout().line(first.running.front().line).paragraph == 1,
            "REPORT first page has only its footer");
    const auto second = pages.at_row(first.top + static_cast<size_t>(first.height + 4), editor.document(), editor.layout());
    require(second.running.size() > 1, "REPORT later page repeats its header and footer");
    require(second.running.front().row < second.top + static_cast<size_t>(second.body_top), "REPORT header is above body");
}

// Rough handling: random edits in both views, a save and reopen along the way, then all undone.
void random_editing() {
    std::mt19937 random(1955);   // the same edits every time
    const auto below = [&](size_t limit) { return static_cast<size_t>(random() % limit); };
    for (const auto& name : kDemos) {
        const auto original = open(name);
        Editor editor;
        editor.load(path_of(name));
        editor.view_width(below(2) ? 84 : 0);
        for (int step = 0; step < 120; ++step) {
            const auto& document = editor.document();
            const size_t paragraph = below(document.size());
            editor.place_cursor({paragraph, below(document[paragraph].size() + 1)});
            switch (below(5)) {
                case 0: editor.type(U"platen "); break;
                case 1: editor.enter(); break;
                case 2: editor.delete_char(); break;
                case 3: editor.toggle_character(CharacterField::Bold); editor.type(U"x"); break;
                default: editor.page_break(); break;
            }
            if (step % 40) continue;
            size_t unencodable = 0;
            WordInfo info;
            const auto saved = format_word(editor.document(), original.info, unencodable);
            const auto reopened = parse_word(saved, info);
            require(info.not_understood.empty() && !unencodable, name + " can be reopened after editing");
            // Text typed right behind a break becomes a paragraph of its own in the file, so compare the text alone.
            require(all_text(reopened) == all_text(editor.document()), name + " keeps its text through editing and saving");
        }
        while (editor.can_undo()) editor.undo();
        size_t unencodable = 0;
        require(format_word(editor.document(), original.info, unencodable) == original.bytes, name + " is whole again after undoing everything");
    }
}
}  // namespace

int main() {
    try {
        open_and_save(); features(); newsletter_fits_one_page(); report_running_text(); random_editing();
        std::cout << "Demo documents passed, " << checks << " checks\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << "Demo documents: " << error.what() << "\n"; return 1; }
}
