// The commands of the Insert menu, on made-up documents.
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "core/editor.hpp"
#include "core/worddoc.hpp"

using namespace ep;

namespace {
int checks = 0;
void require(bool condition, const std::string& reason) {
    ++checks;
    if (!condition) throw std::runtime_error(reason);
}

// The properties of each section, in order.
std::vector<SectionProperties> sections_of(const Document& document) {
    std::vector<SectionProperties> sections;
    for (size_t paragraph = 0; paragraph < document.size(); ++paragraph)
        for (char32_t character : document[paragraph])
            if (is_section_break(character)) sections.push_back(document.section_format(character));
    sections.push_back(document.final_section);
    return sections;
}
Document saved_and_reopened(const Document& document) {
    WordInfo info;
    size_t unencodable = 0;
    return parse_word(format_word(document, info, unencodable), info);
}

// Everything a break can change: the text, and the properties of every section.
std::pair<std::vector<std::u32string>, std::vector<SectionProperties>> contents(const Document& document) {
    std::vector<std::u32string> paragraphs;
    for (size_t paragraph = 0; paragraph < document.size(); ++paragraph) paragraphs.push_back(document[paragraph]);
    return {paragraphs, sections_of(document)};
}

void sections() {
    for (const auto kind : {BreakKind::SamePage, BreakKind::NextPage, BreakKind::OddPage, BreakKind::EvenPage}) {
        Editor editor;
        editor.type(U"first second");
        const auto width = editor.layout().columns_for(0);
        editor.place_cursor({0, 6});
        editor.insert_break(kind);
        require(editor.document().size() == 2 && editor.cursor() == Position{1, 0}, "the cursor goes on in the new section");
        auto sections = sections_of(editor.document());
        require(sections.size() == 2 && sections[1].break_kind == static_cast<unsigned>(kind), "the second section starts as chosen");
        require(editor.layout().columns_for(0) == width && editor.layout().columns_for(1) == width, "the text keeps its width");
        require(sections_of(saved_and_reopened(editor.document())) == sections, "Word files keep the sections");
        editor.undo();
        require(editor.document().size() == 1 && !editor.document().has_section_table && !editor.document().has_final_section,
                "one Undo takes the whole break back");
        editor.redo();
        require(sections_of(editor.document()) == sections, "Redo brings it back");

        // Divide the first section again: the later section must stay as it is.
        editor.place_cursor({0, 2});
        editor.insert_break(BreakKind::EvenPage);
        const auto divided = sections_of(editor.document());
        require(divided.size() == 3 && divided[1].break_kind == 4 && divided[2] == sections[1], "only the divided section changes");
        editor.undo();
        require(sections_of(editor.document()) == sections, "Undo restores a break in the middle");
    }
}

void numbering_goes_on() {
    Editor editor;
    editor.type(U"text");
    editor.insert_break(BreakKind::NextPage);
    const auto sections = sections_of(editor.document());
    require(sections[1].first_page_number == 65535, "page numbers go on in a new section");
}

void columns_and_pages() {
    Editor editor;
    editor.type(U"ab");
    editor.place_cursor({0, 1});
    editor.insert_break(BreakKind::Column);
    require(editor.document()[0] == std::u32string{U'a', kColumnBreak, U'b'}, "a column break stays inside its paragraph");
    editor.undo();
    require(editor.document()[0] == U"ab", "a column break can be undone");
    editor.insert_break(BreakKind::Page);
    require(editor.document().size() == 2 && editor.document()[0].back() == kPageBreak, "a page break ends its paragraph");
}

// Many breaks and edits anywhere, then everything undone and done again.
void random_breaks() {
    std::mt19937 random(1961);
    const BreakKind kinds[] = {BreakKind::SamePage, BreakKind::NextPage, BreakKind::OddPage, BreakKind::EvenPage, BreakKind::Page, BreakKind::Column};
    for (int round = 0; round < 30; ++round) {
        Editor editor;
        editor.view_width(round % 2 ? 80 : 0);
        std::vector<std::vector<SectionProperties>> seen{sections_of(editor.document())};
        for (int step = 0; step < 40; ++step) {
            const size_t paragraph = random() % editor.document().size();
            editor.place_cursor({paragraph, random() % (editor.document()[paragraph].size() + 1)});
            if (random() % 4 == 0) {
                const size_t other = random() % editor.document().size();
                editor.place_cursor({other, random() % (editor.document()[other].size() + 1)}, true);
            }
            const auto before = contents(editor.document());
            if (random() % 3) editor.insert_break(kinds[random() % 6]);
            else if (random() % 2) editor.type(U"some words ");
            else editor.delete_char();
            const auto after = contents(editor.document());
            if (after != before) {
                editor.undo();
                require(contents(editor.document()) == before, "each step undoes exactly");
                editor.redo();
                require(contents(editor.document()) == after, "each step redoes exactly");
            }
            Layout fresh;
            fresh.build(editor.document(), editor.page());
            require(fresh.line_count() == editor.layout().line_count(), "the lines are those of a fresh layout");
        }
        const auto finished = sections_of(editor.document());
        while (editor.can_undo()) editor.undo();
        require(sections_of(editor.document()) == seen[0] && !editor.document().has_final_section, "undoing everything leaves no section");
        while (editor.can_redo()) editor.redo();
        require(sections_of(editor.document()) == finished, "redoing everything brings all sections back");
    }
}
}  // namespace

int main() {
    try {
        sections(); numbering_goes_on(); columns_and_pages(); random_breaks();
        std::cout << "Insert menu passed, " << checks << " checks\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << "Insert menu: " << error.what() << "\n"; return 1; }
}
