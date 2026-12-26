// The commands of the Insert menu, on made-up documents.
#include <ctime>
#include <filesystem>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "core/character.hpp"
#include "core/editor.hpp"
#include "core/utf8.hpp"
#include "core/formatting.hpp"
#include "core/picture_file.hpp"
#include "core/worddoc.hpp"

using namespace ep;

namespace {
int checks = 0;
void require(bool condition, const std::string& reason) {
    ++checks;
    if (!condition) throw std::runtime_error(reason);
}

// A file for one test, gone afterwards. The name fits DOS.
struct TemporaryFile {
    std::string path;
    explicit TemporaryFile(const std::string& name) : path((std::filesystem::temp_directory_path() / (name + ".doc")).string()) {}
    ~TemporaryFile() { std::error_code ignored; std::filesystem::remove(path, ignored); }
};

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
            require(!in_notes && is_note_number(document[paragraph].at(anchor.offset)), "note numbers stand in the text");
        }
    require(numbers == count && texts == count, "each number has one note");
}

// Annotations share the footnotes' numbers and carry their writer's mark.
void annotations() {
    Editor editor;
    editor.type(U"alpha beta gamma");
    editor.place_cursor({0, 5});
    editor.insert_note();
    editor.type(U"foot");
    editor.other_end_of_note();
    editor.place_cursor({0, 11});
    editor.insert_annotation(U"LC", false, false);
    require(editor.in_annotation() && editor.document()[2] == U"\x04LC ", "the note repeats the mark");
    require(character_value(editor.current_format(), CharacterField::Baseline) == 0, "the remark is not raised");
    editor.type(U"why?");
    check_notes(editor.document(), 2);
    require(editor.document()[0] == U"alpha\x05 beta\x04LC gamma", "the mark follows the number");
    require(editor.layout().note_number(editor.document(), {0, 11}) == 2, "both kinds are counted together");
    for (const size_t offset : {11u, 12u, 13u})
        require(character_value(editor.document().char_format(0, offset), CharacterField::Baseline) > 0, "number and mark are raised");

    // Leaving goes behind the mark, and text typed there is ordinary.
    require(editor.other_end_of_note() && editor.cursor() == Position{0, 14}, "leaving returns behind the mark");
    require(!editor.in_annotation() && character_value(editor.current_format(), CharacterField::Baseline) == 0, "text goes on unraised");
    for (const size_t offset : {11u, 12u, 14u}) {
        editor.place_cursor({0, offset});
        require(editor.other_end_of_note() && editor.cursor() == Position{2, 4}, "number and mark lead to the remark");
    }
    const auto reopened = saved_and_reopened(editor.document());
    check_notes(reopened, 2);
    require(reopened[0] == editor.document()[0] && reopened[2] == editor.document()[2], "Word files keep annotations");

    // One Undo takes the annotation away, and Redo brings it back.
    Editor fresh;
    fresh.type(U"one");
    fresh.insert_annotation(U"", true, true);
    const std::u32string words = fresh.document()[1];
    require(words.size() > 16 && words[1] == U' ' && words.back() == U' ' && words.find(U"/20") != words.npos && words.find(U':') != words.npos, "date and time are written out");
    fresh.undo();
    require(fresh.document().size() == 1 && fresh.document()[0] == U"one", "Undo takes the annotation away");
    fresh.redo();
    check_notes(fresh.document(), 1);
    require(fresh.document()[1] == words, "Redo brings the same words back");
    // Not inside another note, and not with a mark that Word's box could not show.
    fresh.place_cursor({1, 2});
    fresh.insert_annotation(U"X", false, false);
    check_notes(fresh.document(), 1);
    bool refused = false;
    try { Editor().insert_annotation(std::u32string(21, U'x'), false, false); } catch (const std::invalid_argument&) { refused = true; }
    require(refused, "a mark that is too long is refused");
    // A mark of the longest size still counts as one.
    Editor longest;
    longest.type(U"a");
    longest.insert_annotation(std::u32string(20, U'x'), false, false);
    require(longest.other_end_of_note() && longest.cursor() == Position{0, 22} &&
            character_value(longest.current_format(), CharacterField::Baseline) == 0, "the longest mark is passed over");
}

// The words of a finished list, one line each, with > for a tab.
std::vector<std::string> list_lines(const Document& document, ListKind kind) {
    std::vector<std::string> lines;
    const auto place = list_place(document, kind);
    require(place.has_value(), "the list is there");
    for (size_t paragraph = place->first + 1; paragraph < place->last; ++paragraph) {
        auto line = to_utf8(document[paragraph]);
        std::replace(line.begin(), line.end(), '\t', '>');
        lines.push_back(line);
    }
    return lines;
}

// Type text in which [ and ] switch hidden text on and off, | ends a paragraph and ^ a page.
void type_marked(Editor& editor, std::string_view text) {
    bool hidden = false;
    const auto apply = [&] { editor.format_character(CharacterField::Hidden, hidden); };
    for (const char32_t letter : from_utf8(text)) {
        if (letter == U'[' || letter == U']') { hidden = letter == U'['; apply(); }
        else if (letter == U'|') { editor.enter(); apply(); }
        else if (letter == U'^') { editor.insert_break(BreakKind::Page); apply(); }
        else editor.type(letter);
    }
}

// Word 5.5 made exactly these lists from the same texts on 2026-12-24.
void lists_like_word() {
    Editor editor;
    type_marked(editor, "[.c.]Chapter One|Body with an [.i.]apple[;] here and [.i.]Zebra[;] there.|[.c.:]Part A|"
        "More [.i.]fruit:pear[;] text [.i.]fruit:apple[;] and [.i.]apple[;].|[.i.whole hidden;]Seen text.^"
        "[.c.]Chapter Two[;] trailing words|[.i.]apple[;] again [.i.]Apple[;] and [.i.]fruit[;] and [.i.]2 cats[;] [.i.]banana|"
        "[.c.::]Deep level|[.i.]a:b:c[;] [.i.]\"quoted; entry\"[;] end^[.i.]apple[;] third page [.i.fruit:apple:red;]x [.c.Hidden heading;]y|[.i.]zoo");
    ListLook look;
    require(editor.make_list(ListKind::Index, look), "an index is made");
    const std::vector<std::string> index = {"2 cats>2", "A", "b", "c>2", "Apple>1, 2, 3", "Banana>2", "Fruit>2", "apple>1", "red>3",
        "pear>1", "Quoted; entry>2", "Whole hidden>1", "Zebra>1", "Zoo>3"};
    require(list_lines(editor.document(), ListKind::Index) == index, "the index is Word's");
    require(editor.make_list(ListKind::Contents, look), "a table of contents is made");
    const std::vector<std::string> contents = {"Chapter One>1", "Part A>1", "Chapter Two>2", "Deep level>2", "Hidden heading>3"};
    require(list_lines(editor.document(), ListKind::Contents) == contents, "the table of contents is Word's");
    require(editor.make_list(ListKind::Index, look) && list_lines(editor.document(), ListKind::Index) == index, "finished lists are not counted");

    Editor harder;
    type_marked(harder, "[.c.\"]Quoted: one[\"]; x|[.i.]\"a:b\":\"c;d\"[;] [.i.]say \"hi\"[;] [.i.]\xC3\x89mile[;] [.i.]Zoo[;] [.i.]eagle[;] "
        "[.i.] spaced [;] [.i.]x: y[;] [.i.](paren)[;] [.i.]$cash[;]|[.i.]co-op[;] [.i.]coat[;] [.i.]co op[;] [.i.]Ab[;] [.i.]aB[;]|"
        "[.c.]No end ;plain semicolon|.i.not hidden;|[.i.]a[;] [.i.];|[.c.:::::]Level six|[.i.]end[|]para");
    harder.make_list(ListKind::Index, look);
    harder.make_list(ListKind::Contents, look);
    const std::vector<std::string> harder_index = {"$cash>1", "(paren)>1", "A>1", "A:b", "c;d>1", "Ab>1", "Co op>1", "Co-op>1", "Coat>1",
        "Eagle>1", "\xC3\x89mile>1", "End>1", "Say \"hi\">1", "Spaced>1", "X", "y>1", "Zoo>1"};
    const std::vector<std::string> harder_contents = {"Quoted: one>1", "No end>1", "Level six>1"};
    require(list_lines(harder.document(), ListKind::Index) == harder_index, "quotation marks, accents and sorting are Word's");
    require(list_lines(harder.document(), ListKind::Contents) == harder_contents, "headings end where Word ends them");
}

// Marking with the boxes' commands, and keeping the lists up to date.
void lists() {
    Editor editor;
    require(!editor.make_list(ListKind::Index, {}) && !editor.modified(), "nothing marked, nothing made");
    editor.type(U"Title");
    editor.enter();
    editor.type(U"About: typewriters; and more");
    editor.enter();
    editor.type(U"The platen is a roller.");
    // A heading with : and ; needs quotation marks to stay whole.
    editor.place_cursor({1, 3});
    editor.set_heading_level(2);
    require(editor.heading_level() == 2 && editor.document()[1] == U".c.:\"About: typewriters; and more\"", "a heading is marked");
    editor.set_heading_level(1);
    require(editor.heading_level() == 1 && editor.document()[1] == U".c.\"About: typewriters; and more\"", "a new level replaces the old one");
    editor.set_heading_level(0);
    require(!editor.heading_level() && editor.document()[1] == U"About: typewriters; and more", "taking the mark away leaves the words");
    editor.undo();
    require(editor.heading_level() == 1, "one Undo for a heading");

    // Marking a word keeps it selected and offers it as the entry.
    editor.place_cursor({2, 4});
    editor.place_cursor({2, 10}, true);
    require(editor.words_at_cursor() == U"platen", "the selection is the entry");
    editor.mark_index_entry(U"platen", U"parts: small");
    require(editor.document()[2] == U"The .i.\"parts: small\":platen;platen is a roller." && editor.words_at_cursor() == U"platen", "the mark goes in front");
    editor.place_cursor({2, editor.document()[2].size() - 3});
    require(editor.words_at_cursor() == U"roller", "without a selection it is the word at the cursor");
    // In a heading the mark must stay outside the heading's own.
    editor.place_cursor({1, 8});
    editor.mark_index_entry(U"typewriters", U"");
    require(editor.document()[1].substr(0, 21) == U".i.typewriters;.c.\"Ab" && editor.heading_level() == 1, "a heading's mark stays whole");
    editor.set_heading_level(3);
    require(editor.document()[1].substr(0, 23) == U".i.typewriters;.c.::\"Ab", "changing the level keeps the index entry");

    const Document marked = editor.document();
    editor.place_cursor({1, 18});   // behind the marks, which looks like the start of the paragraph
    ListLook look;
    look.at_end = false;
    look.numbers = ListLook::Dotted;
    require(editor.make_list(ListKind::Contents, look), "a table of contents at the cursor");
    require(list_place(editor.document(), ListKind::Contents)->first == 1, "it goes before the heading");
    require(list_lines(editor.document(), ListKind::Contents) == std::vector<std::string>{"About: typewriters; and more>1"}, "it lists the heading");
    editor.undo();
    require(editor.document().paragraphs().size() == marked.size() && editor.document()[1] == marked[1], "one Undo for a list");
    editor.redo();

    // The list's own pages count: sixty headings push the text to a later page.
    Editor longer;
    longer.type(U"Cover");
    for (int heading = 0; heading < 60; ++heading) {
        longer.enter();
        longer.type(U"Heading");
        longer.set_heading_level(1);
    }
    longer.place_cursor({0, 5});
    require(longer.make_list(ListKind::Contents, look), "a list longer than a page");
    const auto lines = list_lines(longer.document(), ListKind::Contents);
    require(lines.size() == 60 && lines.front() == "Heading>2" && lines.back() == "Heading>3", "pages are counted with the list in place");
    longer.make_list(ListKind::Contents, look);
    require(list_lines(longer.document(), ListKind::Contents) == lines && !list_place(longer.document(), ListKind::Index), "making it again changes nothing");

    // At the end, a new section keeps the list apart from the text, and in front of the footnotes.
    Editor noted;
    noted.type(U"words");
    noted.insert_note();
    noted.type(U"a note");
    noted.other_end_of_note();
    noted.place_cursor({0, 2});
    noted.mark_index_entry(noted.words_at_cursor(), U"");
    require(noted.make_list(ListKind::Index, {}), "an index with footnotes");
    check_notes(noted.document(), 1);
    require(list_place(noted.document(), ListKind::Index)->first == 1, "the index stands before the notes");
    const auto reopened = saved_and_reopened(noted.document());
    check_notes(reopened, 1);
    require(list_lines(reopened, ListKind::Index) == std::vector<std::string>{"Words>1"}, "Word files keep the index");
    while (noted.can_undo()) noted.undo();
    require(noted.document().size() == 1 && noted.document()[0].empty(), "everything can be undone");

    // Page numbers are the printed ones, in the section's own style.
    Editor styled;
    styled.type(U"one");
    styled.mark_index_entry(U"one", U"");
    PageNumberPatch numbers;
    numbers[static_cast<size_t>(PageNumberField::Place)] = 1;
    numbers[static_cast<size_t>(PageNumberField::Style)] = 2;
    numbers[static_cast<size_t>(PageNumberField::Start)] = 9;
    styled.format_page_numbers(numbers);
    styled.make_list(ListKind::Index, {});
    require(list_lines(styled.document(), ListKind::Index) == std::vector<std::string>{"One>ix"}, "the printed page number is listed");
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
    const std::time_t now = std::time(nullptr);
    Layout fresh;
    fresh.build(editor.document(), editor.page(), *std::localtime(&now)); // Date fields show today.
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

// The demo documents, put into each other in the middle of a sentence.
void inserted_files() {
    const std::filesystem::path folder(EP_DEMOS);
    if (!std::filesystem::exists(folder / "REPORT.DOC")) {
        std::cout << "SKIPPED: the demo documents are not here\n";
        return;
    }
    const std::vector<std::string> names = {"LETTER.DOC", "CHARACTR.DOC", "PARAGRAF.DOC", "INVOICE.DOC", "NEWSLET.DOC", "REPORT.DOC"};
    const auto all_data = [](const Document& document) {
        std::vector<ParagraphData> data;
        for (size_t paragraph = 0; paragraph < document.size(); ++paragraph) data.push_back(document.paragraph_data(paragraph));
        return data;
    };
    const auto notes_in = [](const Document& document) {
        size_t notes = 0;
        for (size_t paragraph = 0; paragraph < document.size(); ++paragraph)
            for (const auto& anchor : document.anchors(paragraph)) notes += anchor.kind == Anchor::NoteText;
        return notes;
    };
    const auto breaks_in = [](const Document& document) {
        size_t breaks = 0;
        for (size_t paragraph = 0; paragraph < document.size(); ++paragraph) breaks += document.section_breaks(paragraph);
        return breaks;
    };
    for (const auto& outer : names) for (const auto& inner : names) {
        Editor editor, source;
        editor.load((folder / outer).string());
        source.load((folder / inner).string());
        editor.type(U"Before after");
        editor.enter();
        editor.place_cursor({0, 7});
        editor.select_all(); editor.copy(); // The user's clipboard must stay as it is.
        editor.place_cursor({0, 7});
        const auto before = all_data(editor.document());
        const size_t notes = notes_in(editor.document()) + notes_in(source.document());
        const size_t breaks = breaks_in(editor.document()) + breaks_in(source.document());
        editor.insert_file((folder / inner).string());
        const auto after = all_data(editor.document());
        require(notes_in(editor.document()) == notes, "all notes of both files are there");
        require(breaks_in(editor.document()) == breaks, "all section breaks of both files are there");
        require(editor.document()[editor.cursor().paragraph] == U"after" && editor.cursor().offset == 0,
                "the cursor stands behind the file, before the rest of the sentence");
        require(after[0].text.starts_with(U"Before ") && after[0].text.substr(7) == source.document()[0], "the file begins at the cursor");
        for (size_t paragraph = 1; paragraph < editor.cursor().paragraph; ++paragraph) {
            const auto original = source.document().paragraph_data(paragraph);
            require(after[paragraph].para_format == original.para_format && after[paragraph].char_formats == original.char_formats,
                    "every paragraph of the file keeps its formatting");
        }
        require(after[editor.cursor().paragraph].para_format == before[0].para_format, "the text behind the file keeps its own");
        check_layout(editor);
        const TemporaryFile file("inserted");
        editor.save(file.path, Editor::FileFormat::Word);
        Editor reopened;
        require(reopened.load(file.path).empty(), "the result opens without anything missing");
        require(notes_in(reopened.document()) == notes && breaks_in(reopened.document()) == breaks, "notes and sections survive saving");
        editor.undo();
        require(all_data(editor.document()) == before, "one Undo takes the whole file out");
        editor.redo();
        require(all_data(editor.document()) == after, "Redo puts it back");
        check_layout(editor);
        editor.paste();
        require(editor.document().size() > after.size(), "the clipboard still holds the user's own text");
    }
}

// A pasted section break must not change the margins of the text behind it.
void pasted_sections() {
    Editor source, editor;
    source.type(U"one");
    source.insert_break(BreakKind::NextPage);
    source.type(U"two");
    const TemporaryFile file("pasted");
    source.save(file.path, Editor::FileFormat::Word);
    editor.type(U"old text");
    const int columns = editor.layout().columns_for(0);
    editor.place_cursor({0, 0});
    editor.insert_file(file.path);
    require(editor.document().has_final_section, "the old text is a section of its own now");
    require(editor.layout().columns_for(editor.document().size() - 1) == columns, "and is as wide as before");
    editor.undo();
    require(!editor.document().has_final_section && !editor.document().has_section_table, "Undo takes the sections away again");
}

// Many breaks and edits anywhere, then everything undone and done again.
// The bookmarks as text, to compare documents.
std::string listed_bookmarks(const Editor& editor) {
    std::string list;
    for (const auto& bookmark : editor.bookmarks())
        list += bookmark.name + " " + std::to_string(bookmark.start.paragraph) + ":" + std::to_string(bookmark.start.offset) + "-" +
            std::to_string(bookmark.end.paragraph) + ":" + std::to_string(bookmark.end.offset) + "|";
    return list;
}

void bookmarks() {
    Editor editor;
    editor.type(U"first words"); editor.enter(); editor.type(U"second line"); editor.enter(); editor.type(U"third");
    editor.place_cursor({1, 0}); editor.place_cursor({1, 6}, true);
    require(!editor.set_bookmark("Second"), "a new bookmark is not a move");
    require(editor.has_selection() && editor.selection()->second == Position{1, 6}, "the selection stays");
    editor.place_cursor({0, 5});
    editor.set_bookmark("Spot");
    require(listed_bookmarks(editor) == "Spot 0:5-0:5|Second 1:0-1:6|", "listed in the order of the text");

    // The same name again moves it, however it is written, and Undo puts it back.
    editor.place_cursor({2, 1});
    require(editor.set_bookmark("SPOT") && listed_bookmarks(editor) == "Second 1:0-1:6|SPOT 2:1-2:1|", "moved, not doubled");
    editor.undo();
    require(listed_bookmarks(editor) == "Spot 0:5-0:5|Second 1:0-1:6|", "undo puts it back");
    editor.redo();
    require(listed_bookmarks(editor) == "Second 1:0-1:6|SPOT 2:1-2:1|", "redo moves it again");

    require(editor.go_to_bookmark("second") && editor.selection()->first == Position{1, 0} && editor.cursor() == Position{1, 6}, "goes to its text");
    require(editor.go_to_bookmark("Spot") && !editor.has_selection() && editor.cursor() == Position{2, 1}, "goes to a single place");
    require(!editor.go_to_bookmark("nowhere") && editor.cursor() == Position{2, 1}, "an unknown name goes nowhere");

    // A stretch over several paragraphs, moved by typing in front of it, survives saving.
    editor.place_cursor({0, 6}); editor.place_cursor({2, 5}, true);
    editor.set_bookmark("Across");
    editor.place_cursor({0, 0}); editor.type(U"The ");
    require(listed_bookmarks(editor) == "Across 0:10-2:5|Second 1:0-1:6|SPOT 2:1-2:1|", "typing moves bookmarks along");
    const TemporaryFile file("epmark");
    editor.save(file.path, Editor::FileFormat::Word);
    Editor reopened;
    reopened.load(file.path);
    require(listed_bookmarks(reopened) == listed_bookmarks(editor), "saved and read back");

    editor.delete_bookmark("Across");
    require(listed_bookmarks(editor) == "Second 1:0-1:6|SPOT 2:1-2:1|", "deleted");
    editor.undo();
    require(listed_bookmarks(editor) == "Across 0:10-2:5|Second 1:0-1:6|SPOT 2:1-2:1|", "undo brings it back");
    const auto before = contents(editor.document());
    editor.delete_bookmark("nothing");
    require(contents(editor.document()) == before, "deleting nothing changes nothing");

    // Footnotes in between keep their links.
    editor.place_cursor({0, 3}); editor.insert_note(); editor.type(U"note");
    editor.place_cursor({0, 0}); editor.place_cursor({1, 2}, true);
    editor.set_bookmark("Second");
    check_notes(editor.document(), 1);
    editor.undo(); check_notes(editor.document(), 1);

    for (const char* bad : {"", "1st", "two words", "a:b", "_x", "abcdefghijklmnopqrstuvwxyzabcdef"}) {
        require(!bookmark_name_problem(bad).empty(), std::string("refuses the name ") + bad);
        bool refused = false;
        try { editor.set_bookmark(bad); } catch (const std::invalid_argument&) { refused = true; }
        require(refused, "a bad name never reaches the document");
    }
    require(bookmark_name_problem("Part_2").empty(), "accepts letters, digits and _");
}

void pictures() {
    const auto kind_of = [](const std::string& bytes) { return recognize_picture(bytes).kind; };
    // First bytes of files that Word 5.5 named itself when it was offered them.
    std::string pcx(128, '\0');
    pcx[0] = 10; pcx[2] = 1; pcx[8] = 63; pcx[9] = 1; pcx[10] = static_cast<char>(199);
    const auto capture = [&] { auto bytes = pcx; bytes[0] = static_cast<char>(205); return bytes; }();
    require(kind_of(pcx) == "PCX" && kind_of(capture) == "Capture", "tells PCX files from Word's captures");
    require(recognize_picture(pcx).across == 320 && recognize_picture(pcx).down == 200, "reads a PCX file's size");
    const auto postscript = recognize_picture("%!PS-Adobe-2.0 EPSF-1.2\r\n%%BoundingBox: -10 0 134 72\r\n");
    require(postscript.kind == "Postscript" && postscript.across == 144 && postscript.down == 72, "reads a PostScript box");
    require(recognize_picture("%!PS\n%%BoundingBox: (atend)\n").across == 0, "a box given later is unknown");
    const std::string tiff("II*\0\10\0\0\0\2\0\0\1\3\0\1\0\0\0\100\1\0\0\1\1\3\0\1\0\0\0\310\0\0\0", 34);
    require(kind_of(tiff) == "TIFF" && recognize_picture(tiff).across == 320 && recognize_picture(tiff).down == 200, "reads a TIFF file's size");
    require(kind_of(std::string("\1\0\0\0\1\0\10\0", 8)) == "Lotus PIC", "knows Lotus pictures");
    for (const auto& whole : {pcx, capture, tiff})
        for (size_t length = 0; length < whole.size(); ++length) recognize_picture(whole.substr(0, length)); // Cut files are safe.
    require(kind_of("").empty() && kind_of("IN;SP1;").empty() && kind_of("hello").empty(), "does not guess at the rest");

    require(picture_link_name("/docs/A.PCX", "/docs/NEWS.DOC") == "A.PCX", "a file beside the document has a short name");
    require(picture_link_name("/docs/pics/A.PCX", "/docs/NEWS.DOC") == "pics\\A.PCX", "a file below it has a DOS path");
    require(picture_link_path("pics\\A.PCX", "/docs/NEWS.DOC") == std::filesystem::path("/docs/pics/A.PCX"), "and is found again");

    Editor editor;
    editor.type(U"Before the picture.");
    editor.enter();
    const auto before = contents(editor.document());
    editor.insert_picture("C:\\TYPEWRTR.SCR", "Capture", 6 * 1440, 6031);
    // Word 5.5 wrote exactly this text, with .G. hidden, when it inserted the same file.
    require(editor.document()[1] == U".G.C:\\TYPEWRTR.SCR;6\";4.188\";Capture", "writes the link as Word does");
    require(editor.document().size() == 3 && editor.cursor() == Position{2, 0}, "the cursor goes behind the picture");
    for (size_t offset = 0; offset < 5; ++offset)
        require(character_value(editor.document().char_format(1, offset), CharacterField::Hidden) == (offset < 3), "hides the introducer only");
    require(paragraph_value(editor.document().para_format(1), ParagraphField::Alignment) == 1, "the picture is centered");
    editor.insert_picture("SMALL.PCX", "PCX", 3 * 1440, 1440);
    const auto& box = editor.layout().lines()[editor.layout().line_of({2, 0})];
    require(box.picture_width == 30 && box.origin == 17 && box.columns.front() == 17, "a small picture stands in the middle");
    editor.undo();
    const auto after = contents(editor.document());
    editor.undo(); require(contents(editor.document()) == before, "a picture undoes in one step");
    editor.redo(); require(contents(editor.document()) == after, "and comes back");
    for (const auto& kind : picture_kinds()) {
        editor.insert_picture("A.X", kind, 1440, 1);
        require(picture_place(editor.document(), editor.cursor().paragraph - 1).has_value(), "shows a box for every kind");
    }
    const std::string path = "insert-picture.doc";
    editor.save(path, Editor::FileFormat::Word);
    Editor loaded; loaded.load(path); std::remove(path.c_str());
    require(contents(loaded.document()) == contents(editor.document()), "pictures are saved");

    Editor middle;
    middle.type(U"onetwo");
    middle.place_cursor({0, 3});
    middle.insert_picture("A.PCX", "PCX", 1440, 1440);
    require(middle.document().size() == 3 && middle.document()[0] == U"one" && middle.document()[2] == U"two", "text around the cursor is kept");
    for (const auto& bad : {std::pair{"", "PCX"}, std::pair{"a;b.pcx", "PCX"}, std::pair{"a.pcx", "GIF"}}) {
        bool refused = false;
        try { middle.insert_picture(bad.first, bad.second, 1440, 1440); } catch (const std::invalid_argument&) { refused = true; }
        require(refused && middle.document().size() == 3, "a link Word can't read is refused");
    }
    middle.insert_note();
    bool refused = false;
    try { middle.insert_picture("a.pcx", "PCX", 1440, 1440); } catch (const std::invalid_argument&) { refused = true; }
    require(refused, "no picture inside a footnote");
}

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

PageNumberPatch number_patch(std::initializer_list<std::pair<PageNumberField, int>> values) {
    PageNumberPatch patch;
    for (const auto& [field, value] : values) patch[static_cast<size_t>(field)] = value;
    return patch;
}

// The number on each page of the sheet, as "row in page:column:text"; empty when none is printed.
std::vector<std::string> printed_numbers(Editor& editor) {
    std::vector<std::string> marks;
    auto& view = editor.page_view();
    while (!view.settle_some(editor.document(), editor.layout())) {}
    for (size_t row = 0;;) {
        const auto& page = view.at_row(row, editor.document(), editor.layout());
        const auto mark = page_number_mark(page, editor.layout().widest_columns());
        marks.push_back(mark.text.empty() ? "" : std::to_string(mark.row - page.top) + ":" + std::to_string(mark.column) + ":" + mark.text);
        if (page.next >= editor.layout().line_count()) return marks;
        row = page.top + static_cast<size_t>(page.height + 4);
    }
}

void page_numbers() {
    const std::pair<size_t, const char*> styled[] = {{1, "1 I i A a"}, {4, "4 IV iv D d"}, {26, "26 XXVI xxvi Z z"},
        {27, "27 XXVII xxvii AA aa"}, {1994, "1994 MCMXCIV mcmxciv 1994 1994"}, {0, "0 0 0 0 0"}, {4000, "4000 4000 4000 4000 4000"}};
    for (const auto& [number, expected] : styled) {
        std::string all;
        for (unsigned style = 0; style < 5; ++style) all += (style ? " " : "") + page_number_text(number, style);
        require(all == expected, "number styles of " + std::to_string(number));
    }
    // What Word's own box shows before anything is changed.
    const SectionProperties standard;
    require(page_number_value(standard, PageNumberField::Place) == 0 && page_number_value(standard, PageNumberField::Distance) == 720 &&
            page_number_value(standard, PageNumberField::Left) == 10440, "Word's standard number position");
    // At the bottom Word stores 10.5 inches from the top for half an inch.
    auto bottom = page_numbers_change(standard, number_patch({{PageNumberField::Place, 2}}));
    require(bottom.page_number_bottom && bottom.auto_page_number && bottom.page_number_top == 15120, "a number at the bottom");
    MarginPatch shorter;
    shorter[static_cast<size_t>(MarginField::Height)] = 15840 - 1440;
    require(page_number_value(margins_change(bottom, shorter), PageNumberField::Distance) == 720, "a shorter page keeps the number near the bottom");
    for (const auto& wrong : {number_patch({{PageNumberField::Distance, 15841}}), number_patch({{PageNumberField::Left, 12241}}),
                              number_patch({{PageNumberField::Place, 3}}), number_patch({{PageNumberField::Style, 5}})}) {
        bool refused = false;
        try { page_numbers_change(standard, wrong); } catch (const std::invalid_argument&) { refused = true; }
        require(refused, "a value outside the page is refused");
    }
    // Three pages in two sections; the second restarts in small roman numerals.
    Editor editor;
    editor.view_width(65);
    editor.type(U"one"); editor.insert_break(BreakKind::Page); editor.type(U"two");
    editor.insert_break(BreakKind::NextPage); editor.type(U"three");
    require(printed_numbers(editor) == std::vector<std::string>({"", "", ""}), "no numbers at first");
    editor.format_page_numbers(number_patch({{PageNumberField::Place, 2}, {PageNumberField::Alignment, 1},
                                             {PageNumberField::Style, 2}, {PageNumberField::Start, 4}}));
    require(printed_numbers(editor) == std::vector<std::string>({"", "", "55:65:iv"}), "only the section with the cursor is numbered");
    editor.place_cursor({0, 0});
    editor.format_page_numbers(number_patch({{PageNumberField::Place, 1}, {PageNumberField::Alignment, 2}}));
    require(printed_numbers(editor) == std::vector<std::string>({"0:34:1", "0:34:2", "55:65:iv"}), "each section has its own numbers");
    editor.select_all();
    const auto mixed = editor.page_number_values();
    require(!mixed[0] && !mixed[2] && mixed[1] == 720, "settings that differ are left empty");
    editor.format_page_numbers(number_patch({{PageNumberField::Start, 65535}}));
    require(printed_numbers(editor) == std::vector<std::string>({"0:34:1", "0:34:2", "55:64:iii"}), "numbers go on from the section before");
    editor.undo();
    require(printed_numbers(editor) == std::vector<std::string>({"0:34:1", "0:34:2", "55:65:iv"}), "Undo brings the start back");
    // A file keeps everything, including a distance of zero, which is not Word's standard.
    editor.format_page_numbers(number_patch({{PageNumberField::Distance, 0}, {PageNumberField::Left, 0}}));
    TemporaryFile file("pagenum");
    editor.save(file.path, Editor::FileFormat::Word);
    Editor reopened;
    reopened.load(file.path);
    require(sections_of(reopened.document()) == sections_of(editor.document()), "page numbers survive saving");
}

int main() {
    try {
        sections(); numbering_goes_on(); columns_and_pages(); footnotes(); annotations(); lists_like_word(); lists(); note_numbers(); inserted_files(); pasted_sections(); bookmarks(); pictures(); page_numbers(); random_breaks();
        std::cout << "Insert menu passed, " << checks << " checks\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << "Insert menu: " << error.what() << "\n"; return 1; }
}
