// The commands of the Insert menu, on made-up documents.
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "core/character.hpp"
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

size_t numbers_in(const Document& document) {
    size_t count = 0;
    for (size_t paragraph = 0; paragraph < document.size(); ++paragraph)
        for (const auto& anchor : document.anchors(paragraph)) count += anchor.kind == Anchor::NoteReference;
    return count;
}
// Every note number must have its note, in the same order. Notes are found by the text put in them.
void check_notes(const Document& document, size_t count) {
    size_t numbers = 0, texts = 0;
    bool in_notes = false;
    for (size_t paragraph = 0; paragraph < document.size(); ++paragraph)
        for (const auto& anchor : document.anchors(paragraph)) {
            if (anchor.kind == Anchor::NoteText) { ++texts; in_notes = true; require(anchor.offset == 0, "a note begins its paragraph"); }
            if (anchor.kind != Anchor::NoteReference) continue;
            ++numbers;
            require(!in_notes && document[paragraph].at(anchor.offset) == kNoteNumber, "note numbers stand in the text");
        }
    require(numbers == count && texts == count, "each number has one note");
}

void footnotes() {
    Editor editor;
    editor.type(U"alpha beta gamma");
    const auto insert_after = [&](size_t offset, std::u32string_view words) {
        editor.place_cursor({0, offset});
        editor.insert_note();
        require(editor.in_note(), "the cursor goes into the note");
        editor.type(words);
        require(editor.other_end_of_note() && editor.cursor() == Position{0, offset + 1}, "leaving returns behind the number");
        require(character_value(editor.current_format(), CharacterField::Baseline) == 0, "text goes on unraised");
    };
    // Out of order: the notes must still end up in the order of their numbers.
    insert_after(16, U"third");
    insert_after(5, U"first");
    insert_after(11, U"second");
    check_notes(editor.document(), 3);
    const auto note = [&](size_t paragraph) { return editor.document()[paragraph].substr(2); };
    require(editor.document().size() == 4 && note(1) == U"first" && note(2) == U"second" && note(3) == U"third", "notes follow the order of the text");

    const auto reopened = saved_and_reopened(editor.document());
    check_notes(reopened, 3);
    require(reopened[2] == editor.document()[2], "Word files keep the notes");

    // From a number to its note and back.
    editor.place_cursor({0, 9});
    const bool found = editor.other_end_of_note();
    require(!found, "only a number leads to a note");
    editor.place_cursor({0, 12});
    require(editor.other_end_of_note() && editor.cursor() == Position{2, 2}, "the second number leads to the second note");
    editor.insert_note();
    check_notes(editor.document(), 3);

    // Deleting a number deletes its note; one Undo brings both back.
    editor.place_cursor({0, 5});
    editor.delete_char();
    check_notes(editor.document(), 2);
    require(note(1) == U"second", "the right note goes");
    editor.undo();
    check_notes(editor.document(), 3);
    while (editor.can_undo()) editor.undo();
    check_notes(editor.document(), 0);
    require(editor.document().size() == 1, "undoing everything removes the notes");
    while (editor.can_redo()) editor.redo();
    check_notes(editor.document(), 2);

    // The number goes behind a selection, which stays in the text; bold does not reach the note.
    Editor bold;
    bold.toggle_character(CharacterField::Bold);
    bold.type(U"strong words");
    bold.place_cursor({0, 0});
    bold.place_cursor({0, 6}, true);
    bold.insert_note();
    require(bold.document()[0] == std::u32string(U"strong") + kNoteNumber + U" words", "the number follows the selection");
    require(!character_value(bold.current_format(), CharacterField::Bold), "notes are not bold");
    bold.undo();
    require(bold.document()[0] == U"strong words" && bold.document().size() == 1, "one Undo removes number and note");
}

// The numbers people see: what each special character stands for, in the order of the document.
std::vector<size_t> shown_numbers(const Editor& editor) {
    std::vector<size_t> numbers;
    const auto& document = editor.document();
    for (size_t paragraph = 0; paragraph < document.size(); ++paragraph)
        for (size_t offset = 0; offset < document[paragraph].size(); ++offset)
            if (document[paragraph][offset] == kNoteNumber) numbers.push_back(editor.layout().note_number(document, {paragraph, offset}));
    return numbers;
}
// A layout kept up to date edit by edit must equal one made from scratch.
void check_layout(const Editor& editor) {
    Layout fresh;
    fresh.build(editor.document(), editor.page());
    require(fresh.line_count() == editor.layout().line_count(), "the lines are those of a fresh layout");
    for (size_t line = 0; line < fresh.line_count(); ++line) {
        const Line& expected = fresh.line(line);
        const Line& kept = editor.layout().line(line);
        require(kept.paragraph == expected.paragraph && kept.start == expected.start && kept.length == expected.length &&
                kept.columns == expected.columns, "each line is that of a fresh layout");
    }
    const auto& document = editor.document();
    for (size_t paragraph = 0; paragraph < document.size(); ++paragraph)
        for (size_t offset = 0; offset < document[paragraph].size(); ++offset)
            if (document[paragraph][offset] == kNoteNumber)
                require(fresh.note_number(document, {paragraph, offset}) == editor.layout().note_number(document, {paragraph, offset}),
                        "note numbers are those of a fresh layout");
}

void note_numbers() {
    Editor editor;
    editor.type(U"a b c d e f g h i j k l");
    // From the end to the start, so each new note renumbers all others, past nine as well.
    for (size_t letter = 12; letter-- > 0;) {
        editor.place_cursor({0, letter * 2 + 1});
        editor.insert_note();
        check_layout(editor);
    }
    std::vector<size_t> expected;
    for (int round = 0; round < 2; ++round) for (size_t number = 1; number <= 12; ++number) expected.push_back(number);
    require(shown_numbers(editor) == expected, "twelve notes count from one to twelve in text and notes");
    // Numbering begins again in a new section.
    editor.place_cursor({0, 15});
    editor.insert_break(BreakKind::NextPage);
    check_layout(editor);
    const auto divided = shown_numbers(editor);
    require(divided[4] == 5 && divided[5] == 1 && divided[12 + 5] == 1, "a new section starts at one again");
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
            if (random() % 5 == 0) editor.insert_note();
            else if (random() % 2 && !editor.in_note()) editor.insert_break(kinds[random() % 6]);
            else if (random() % 2) editor.type(U"some words ");
            else editor.delete_char();
            const auto after = contents(editor.document());
            check_notes(editor.document(), numbers_in(editor.document()));
            if (after != before) {
                editor.undo();
                require(contents(editor.document()) == before, "each step undoes exactly");
                editor.redo();
                require(contents(editor.document()) == after, "each step redoes exactly");
            }
            check_layout(editor);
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
        sections(); numbering_goes_on(); columns_and_pages(); footnotes(); note_numbers(); random_breaks();
        std::cout << "Insert menu passed, " << checks << " checks\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << "Insert menu: " << error.what() << "\n"; return 1; }
}
