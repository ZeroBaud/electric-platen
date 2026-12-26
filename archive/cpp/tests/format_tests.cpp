// Paragraph formatting, file evidence and incremental layout have independent checks.
#include "core/editor.hpp"
#include "core/ruler.hpp"
#include "core/formatting.hpp"
#include "core/textio.hpp"
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <random>
#include <stdexcept>

// Run the section margin cases from their own small translation unit.
void format_margins_tests();
// Run the section-specific history, storage and geometry checks.
void format_section_tests();

namespace {
using namespace ep;

// Fail in release builds too, naming the behavior being checked.
void require(bool passed, const char* message) {
    if (!passed) throw std::runtime_error(message);
}
// Keep generated files inside the test's working tree and remove them on every exit.
struct TestFile {
    std::string path; // Local temporary DOC name, never a printer destination.
    // Distinct test executables do not share this filename.
    explicit TestFile(std::string name) : path("format-test-" + name + ".doc") {}
    // Test files are disposable, including after an exception.
    ~TestFile() { std::remove(path.c_str()); }
};
// A field-sized patch mirrors a single changed dialog control.
ParagraphPatch patch(ParagraphField field, int value) {
    ParagraphPatch result;
    result[static_cast<size_t>(field)] = value;
    return result;
}
// Read the model without depending on how the screen draws it.
int value(const Editor& editor, size_t paragraph, ParagraphField field) {
    return paragraph_value(editor.document().para_format(paragraph), field);
}
// Capture complete content to detect accidental changes to unrelated properties.
std::vector<ParagraphData> contents(const Document& document) {
    std::vector<ParagraphData> result;
    for (size_t paragraph = 0; paragraph < document.size(); ++paragraph) result.push_back(document.paragraph_data(paragraph));
    return result;
}
// Simulate Enter at paragraph boundaries instead of inserting a control into text.
void type_paragraphs(Editor& editor, std::u32string_view text) {
    size_t start = 0;
    for (size_t offset = 0; offset < text.size(); ++offset) {
        if (text[offset] != U'\n') continue;
        editor.type(text.substr(start,offset-start));
        editor.enter();
        start = offset + 1;
    }
    editor.type(text.substr(start));
}
// Exercise exact decimal conversions, rounding, limits and malformed input without floating point.
void measurements() {
    for (const auto& [text, twips] : std::vector<std::pair<std::string, int>>{
            {"1\"",1440}, {"0.5",720}, {" 2.54 cm ",1440}, {"72pt",1440},
            {"-0.5 in",-720}, {"+12 PT",240}, {".25\"",360}, {"0.00035",1},
            {"-0.00035",-1}, {"45.5104",65535}, {"0.1667\"",240}, {"0",0}})
        require(measurement_twips(text) == twips, "typed unit conversion");
    for (const auto* text : {"", ".", "--1", "1..2", "1in garbage", "1mm", "1e3", "NaN", "46", "99999999999999", "0.0000001"})
        require(!measurement_twips(text), "reject invalid measurement");
    for (int twips = -32768; twips <= 65535; ++twips)
        require(measurement_twips(measurement_label(twips)) == twips, "inch display round trip for every representable twip");
    for (int twips = 0; twips <= 65535; ++twips)
        require(measurement_twips(distance_in_points(twips)) == twips, "point display round trip for every distance");
    require(distance_in_points(120) == "6 pt" && distance_in_points(125) == "6.25 pt", "trimmed point labels");
    require(measurement_twips("1.5", "li") == 360 && measurement_twips("6", "pt") == 120 && measurement_twips("2 lines") == 480 &&
            measurement_twips("1 in", "li") == 1440, "a number alone takes the field's usual unit");
    require(measurement_label(1440) == "1\"" && measurement_label(720) == "0.5\"", "trimmed inch labels");
}
// Byte masks are checked against an independent expected change, including long opaque tails.
void property_bytes() {
    const std::vector<std::pair<ParagraphField, int>> changes = {
        {ParagraphField::Alignment,3}, {ParagraphField::Left,65535}, {ParagraphField::Right,720},
        {ParagraphField::First,-32768}, {ParagraphField::Spacing,-80}, {ParagraphField::Before,240},
        {ParagraphField::After,65535}, {ParagraphField::KeepTogether,1}, {ParagraphField::KeepNext,1}};
    const std::array<size_t,9> offsets = {1,6,4,8,10,12,14,1,1};
    for (size_t field_index = 0; field_index < changes.size(); ++field_index) {
        const auto [field, wanted] = changes[field_index];
        for (size_t length = 0; length <= 108; ++length) {
            FormatBytes original(length, '\0');
            for (size_t byte = 0; byte < length; ++byte) original[byte] = static_cast<char>((byte * 17 + 32) & 255);
            const auto changed = paragraph_change(original, field, wanted);
            require(paragraph_value(changed, field) == wanted, "changed field reads back");
            const size_t offset = offsets[field_index];
            for (size_t byte = 0; byte < original.size(); ++byte)
                if (byte != offset && (offset == 1 || byte != offset + 1))
                    require(changed[byte] == original[byte], "untouched paragraph bytes survive");
            if (offset == 1 && length > 1) {
                const unsigned mask = field == ParagraphField::Alignment ? 3 : field == ParagraphField::KeepTogether ? 4 : 8;
                require((static_cast<unsigned char>(changed[1]) & ~mask) == (static_cast<unsigned char>(original[1]) & ~mask), "unrelated flag bits survive");
            }
        }
    }
    require(paragraph_change({}, ParagraphField::Before, 240) == FormatBytes("\x3c\0\x1e\0\0\0\0\0\0\0\xf0\0\xf0\0",14), "standard prefix expansion");
    require(paragraph_change({}, ParagraphField::Left, 0).empty(), "semantic no-op preserves prefix");
    require(paragraph_value({}, ParagraphField::Spacing) == 240, "implicit single spacing");
    require(!paragraph_value_valid(ParagraphField::Left,-1) && !paragraph_value_valid(ParagraphField::First,32768) &&
            !paragraph_value_valid(ParagraphField::Alignment,4) && !paragraph_value_valid(ParagraphField::Spacing,-81), "property limits");
    require(paragraph_layout(paragraph_change({}, ParagraphField::Spacing,40000)).spacing == 40000, "unsigned spacing above signed range");
    require(!paragraph_value_valid(ParagraphField::Spacing,65456), "positive spacing cannot alias the Auto sentinel");
}

// Each individual control supports apply, undo and redo across mixed paragraphs.
void every_field_history() {
    Editor editor;
    type_paragraphs(editor,U"first\nsecond");
    editor.place_cursor({0,0});
    const ParagraphPatch different = {3,720,360,-240,480,120,240,1,1};
    editor.format_paragraph(different);
    editor.select_all();
    const auto common = editor.paragraph_values();
    for (const auto& field : common) require(!field, "every mixed property is empty");
    for (size_t field = 0; field < different.size(); ++field) {
        const auto before = contents(editor.document());
        editor.format_paragraph(patch(static_cast<ParagraphField>(field),*different[field]));
        const auto after = contents(editor.document());
        require(value(editor,1,static_cast<ParagraphField>(field)) == *different[field], "each control applies to all touched paragraphs");
        editor.undo();
        require(contents(editor.document()) == before, "each control undoes exactly once");
        editor.redo();
        require(contents(editor.document()) == after, "each control redoes exactly once");
        editor.undo();
    }
}
// Mixed and reverse selections include every touched paragraph, and OK is one history step.
void selection_and_history() {
    Editor editor;
    type_paragraphs(editor,U"alpha\nbeta\ngamma");
    editor.place_cursor({0,0});
    editor.format_paragraph(patch(ParagraphField::Alignment,1));
    editor.place_cursor({1,1},true);
    auto common = editor.paragraph_values();
    require(!common[0] && common[1] == 0, "mixed values are empty");
    const auto before = contents(editor.document());
    const auto selected_before = editor.selection();
    ParagraphPatch draft;
    draft[static_cast<size_t>(ParagraphField::Left)] = 720;
    draft[static_cast<size_t>(ParagraphField::First)] = -360;
    draft[static_cast<size_t>(ParagraphField::Before)] = 240;
    editor.format_paragraph(draft);
    require(value(editor,0,ParagraphField::Alignment) == 1 && value(editor,1,ParagraphField::Alignment) == 0, "unchanged mixed alignment retained");
    require(value(editor,0,ParagraphField::Left) == 720 && value(editor,1,ParagraphField::Left) == 720 && value(editor,2,ParagraphField::Left) == 0, "only touched paragraphs change");
    const auto after = contents(editor.document());
    editor.undo();
    require(contents(editor.document()) == before && editor.selection() == selected_before, "one undo restores whole draft and selection");
    editor.redo();
    require(contents(editor.document()) == after && editor.selection() == selected_before, "one redo restores whole draft");
    editor.place_cursor({2,0});
    editor.place_cursor({1,0},true);
    editor.format_paragraph(patch(ParagraphField::Right,360));
    require(value(editor,1,ParagraphField::Right) == 360 && value(editor,2,ParagraphField::Right) == 360, "reverse selection touches both endpoints");
    editor.place_cursor({1,0});
    editor.format_paragraph(patch(ParagraphField::After,240));
    require(value(editor,0,ParagraphField::After) == 0 && value(editor,1,ParagraphField::After) == 240, "no selection formats cursor paragraph");
    const auto last_change = contents(editor.document());
    editor.format_paragraph({});
    editor.format_paragraph(patch(ParagraphField::After,240));
    editor.undo();
    require(contents(editor.document()) != last_change, "empty or unchanged draft creates no history step");
    bool rejected = false;
    try { editor.format_paragraph(patch(ParagraphField::Right,-1)); } catch (const std::invalid_argument&) { rejected = true; }
    require(rejected, "invalid patch rejected before mutation");
}
// All exposed fields survive a disk save and reimport, alongside character/section metadata.
void saved_properties() {
    Editor editor;
    type_paragraphs(editor,U"first\nsecond");
    editor.select_all();
    ParagraphPatch draft = {3,720,360,-240,-80,120,480,1,1};
    editor.format_paragraph(draft);
    const auto expected = contents(editor.document());
    TestFile file("saved");
    editor.save(file.path,Editor::FileFormat::Word);
    Editor loaded;
    require(loaded.load(file.path).empty(), "saved paragraph document has no limitations");
    require(contents(loaded.document()) == expected, "all paragraph values round trip through disk");
    for (size_t field = 0; field < draft.size(); ++field)
        require(value(loaded,0,static_cast<ParagraphField>(field)) == *draft[field], "every saved field reloads");
    editor.undo();
    require(editor.modified(), "undo after save marks document changed");
    editor.redo();
    require(!editor.modified(), "redo returns to saved state");
}
// A full rebuild must match all wrapped coordinates and both pagination engines.
void compare_layout(Editor& editor) {
    Layout rebuilt;
    rebuilt.build(editor.document(),editor.page());
    const auto& actual = editor.layout();
    require(actual.line_count() == rebuilt.line_count(), "incremental line count");
    PageView fresh_pages;
    for (size_t index = 0; index < actual.line_count(); ++index) {
        const auto& cached = actual.line(index);
        const auto& fresh = rebuilt.line(index);
        require(cached.paragraph == fresh.paragraph && cached.start == fresh.start && cached.length == fresh.length &&
            cached.origin == fresh.origin && cached.columns == fresh.columns && cached.blank == fresh.blank &&
            cached.page_number == fresh.page_number && cached.page_line == fresh.page_line && cached.page_rules == fresh.page_rules &&
            cached.automatic_page == fresh.automatic_page && cached.keep == fresh.keep, "incremental rows equal full rebuild");
        if (editor.page().layout_width)
            require(editor.page_view().locate(index,editor.document(),actual) == fresh_pages.locate(index,editor.document(),rebuilt), "incremental printed placement equals full rebuild");
    }
}
// Deterministic tiny pages test visible keep effects, oversized groups and hard breaks.
void keep_pagination() {
    ParagraphData first{U"123456789012345",{}, {},{}};
    ParagraphData second{U"1234567890",{}, {},paragraph_change({},ParagraphField::KeepTogether,1)};
    Document document(std::vector<ParagraphData>{first,second});
    PageSetup setup{.form_lines=4,.top_margin=0,.bottom_margin=0,.columns=5};
    Layout layout;
    layout.build(document,setup);
    require(layout.page_of(3) == 2 && layout.line_on_page(3) == 1 && layout.page_of(4) == 2, "keep together moves paragraph from page foot");
    document.has_final_section = true;
    document.final_section.column_width = 720;
    document.final_section.text_height = 960;
    setup.layout_width = 1;
    layout.build(document,setup);
    PageView pages;
    require(pages.locate(3,document,layout).page == 2 && pages.locate(4,document,layout).page == 2, "printed keep together");
    // The heading starts on the last row unless kept with the following paragraph.
    first.text = U"123456789012345";
    second.text = U"head";
    second.para_format = paragraph_change({},ParagraphField::KeepNext,1);
    ParagraphData third{U"tail",{}, {},{}};
    document = Document(std::vector<ParagraphData>{first,second,third});
    setup.layout_width = 0;
    layout.build(document,setup);
    require(layout.page_of(3) == 2 && layout.page_of(4) == 2, "keep with next moves heading");
    second.text = std::u32string(50,U'a');
    second.para_format = paragraph_change({},ParagraphField::KeepTogether,1);
    document = Document(std::vector<ParagraphData>{first,second,third});
    layout.build(document,setup);
    require(layout.pages() > 2, "oversized keep group splits rather than looping");
    second.text = U"head\f";
    second.para_format = paragraph_change({},ParagraphField::KeepNext,1);
    document = Document(std::vector<ParagraphData>{first,second,third});
    layout.build(document,setup);
    require(layout.page_of(layout.line_count()-1) == 2, "explicit break overrides keep with next");
    // A kept paragraph moves to the next newspaper column before it needs a new sheet.
    second.text = U"1234567890";
    second.para_format = paragraph_change({},ParagraphField::KeepTogether,1);
    document = Document(std::vector<ParagraphData>{first,second,third});
    document.has_final_section = true;
    document.final_section.columns = 2;
    document.final_section.column_width = 720;
    document.final_section.text_height = 960;
    document.final_section.column_spacing = 144;
    setup.layout_width = 1;
    layout.build(document,setup);
    pages = PageView{};
    const auto heading = pages.locate(3,document,layout);
    const auto continuation = pages.locate(4,document,layout);
    require(heading.page == 1 && heading.left == 8 && heading.row == 1 && continuation.left == 8 && continuation.row == 2, "keep moves to next column without balancing it apart");
}

// A wider page field can push its kept heading to a new page without a text edit.
void page_field_keeps() {
    ParagraphData filler{U"1234567890",{}, {},{}};
    ParagraphData heading{U"head",{}, {},paragraph_change({},ParagraphField::KeepNext,1)};
    ParagraphData field{U"abcd\x01",{}, {},paragraph_change({},ParagraphField::KeepTogether,1)};
    field.char_formats.resize(field.text.size());
    field.char_formats.back() = FormatBytes("\0\0\x18\x40",4);
    Document document(std::vector<ParagraphData>{filler,heading,field});
    document.has_final_section = true;
    document.final_section.column_width = 720;
    document.final_section.text_height = 960;
    const PageSetup setup{.layout_width=1};
    Layout layout;
    layout.build(document,setup);
    PageView pages;
    require(pages.locate(2,document,layout).page == 1, "heading initially fits with one-digit page field");
    require(layout.hint_page_fields(document,3,10), "page field gains a digit");
    require(layout.changed_from() <= 2 && layout.page_of(2) == 2, "Draft revisits kept heading before widened field");
    require(pages.locate(2,document,layout).page == 2, "printed page cache revisits kept heading");
    Layout rebuilt;
    rebuilt.build(document,setup);
    require(rebuilt.hint_page_fields(document,3,10), "independent field-width rebuild");
    PageView rebuilt_pages;
    for (size_t index = 0; index < layout.line_count(); ++index)
        require(pages.locate(index,document,layout) == rebuilt_pages.locate(index,document,rebuilt), "field width cache equals full rebuild");
}

// Coordinate checks show that each exposed measurement changes both views, at cell precision.
void visible_measurements() {
    Editor editor;
    editor.type(U"one two three four five six seven eight nine ten");
    for (const int view : {0,76}) {
        editor.view_width(view);
        editor.format_paragraph({0,720,720,720,480,240,240,0,0});
        const auto& lines = editor.layout().lines();
        require(lines.front().blank && lines[1].origin == 10 && lines[2].blank && lines.back().outside, "indents, line and paragraph spacing visible");
        const auto left_origin = lines[1].origin;
        editor.format_paragraph(patch(ParagraphField::Alignment,2));
        require(editor.layout().line(1).origin > left_origin, "right alignment moves text");
        editor.format_paragraph(patch(ParagraphField::Alignment,1));
        require(editor.layout().line(1).origin > left_origin, "centre alignment moves text");
        compare_layout(editor);
    }
}

// Independently random documents include small multicolumn sections and opaque tab records.
void random_documents() {
    std::mt19937 random(0xB055);
    for (size_t trial = 0; trial < 12; ++trial) {
        std::vector<ParagraphData> paragraphs(5 + random()%12);
        for (auto& paragraph : paragraphs) {
            const size_t length = random()%250;
            for (size_t character = 0; character < length; ++character)
                paragraph.text += character%7 == 0 ? U' ' : character%19 == 0 ? U'\t' : U'a' + random()%26;
            paragraph.para_format = paragraph_change({},ParagraphField::Alignment,static_cast<int>(random()%4));
            paragraph.para_format = paragraph_change(paragraph.para_format,ParagraphField::KeepTogether,static_cast<int>(random()%2));
            paragraph.para_format = paragraph_change(paragraph.para_format,ParagraphField::KeepNext,static_cast<int>(random()%2));
        }
        Document document(paragraphs);
        document.has_final_section = true;
        document.final_section.columns = 1 + random()%3;
        document.final_section.column_width = static_cast<uint16_t>((10 + random()%30)*144);
        document.final_section.text_height = static_cast<uint16_t>((4 + random()%16)*240);
        TestFile file("random");
        size_t lost = 0;
        write_file(file.path,format_word(document,{},lost));
        Editor editor;
        require(editor.load(file.path).empty(), "random format document loads safely");
        editor.view_width(trial%2 ? 76 : 0);
        for (size_t operation = 0; operation < 120; ++operation) {
            const size_t paragraph = random()%editor.document().size();
            editor.place_cursor({paragraph,random()%(editor.document()[paragraph].size()+1)});
            switch (random()%6) {
                case 0: editor.enter(); break;
                case 1: editor.delete_char(); break;
                case 2: editor.type(U" another "); break;
                case 3: editor.undo(); break;
                case 4: editor.redo(); break;
                default: editor.format_paragraph(patch(ParagraphField::Before,static_cast<int>(random()%3)*240)); break;
            }
            compare_layout(editor);
        }
    }
}
// Random edits exercise stale-page invalidation, mixed patches and repeated undo/redo.
void random_operations() {
    std::mt19937 random(0xF04A7);
    for (const int view : {0,76,130}) {
        Editor editor;
        type_paragraphs(editor,std::u32string(900,U'a') + U"\nheading\n" + std::u32string(1800,U'b') + U"\nlast");
        editor.view_width(view);
        for (size_t operation = 0; operation < 650; ++operation) {
            const size_t paragraph = random() % editor.document().size();
            editor.place_cursor({paragraph, random() % (editor.document()[paragraph].size()+1)});
            switch (random() % 8) {
                case 0: editor.type(U" text "); break;
                case 1: editor.enter(); break;
                case 2: editor.backspace(); break;
                case 3: editor.undo(); break;
                case 4: editor.redo(); break;
                default: {
                    const size_t target = random() % editor.document().size();
                    editor.place_cursor({target,random() % (editor.document()[target].size()+1)},true);
                    ParagraphPatch draft;
                    for (size_t field = 0; field < draft.size(); ++field) {
                        if (random() % 3) continue;
                        if (field == 0) draft[field] = static_cast<int>(random()%4);
                        else if (field >= 7) draft[field] = static_cast<int>(random()%2);
                        else if (field == 3) draft[field] = static_cast<int>(random()%1441)-720;
                        else draft[field] = static_cast<int>(random()%5)*120;
                    }
                    editor.format_paragraph(draft);
                    break;
                }
            }
            compare_layout(editor);
        }
    }
}
// Real Word prefixes corroborate the standard direct base, Auto sentinel and known flags.
void sample_evidence() {
    const std::filesystem::path root(EP_FORMAT_SAMPLES);
    // The samples are Microsoft's and not in the repository.
    if (!std::filesystem::exists(root/"REPORT.DOC")) {
        std::cout << "SKIPPED: no Word samples to compare with\n";
        return;
    }
    size_t standard = 0, automatic = 0, keep = 0;
    for (const auto* name : {"MEMO.DOC","NEWS.DOC","REPORT.DOC","WINNERS.DOC"}) {
        if (!std::filesystem::exists(root / name)) {
            std::cout << "SKIPPED: no Word sample " << name << '\n';
            return;
        }
        WordInfo info;
        auto document = parse_word(read_file((root/name).string()),info);
        const auto before = contents(document);
        for (size_t paragraph = 0; paragraph < document.size(); ++paragraph) {
            const auto& bytes = document.para_format(paragraph);
            if (bytes.size() >= 3 && static_cast<unsigned char>(bytes[0]) == 60 && bytes[2] == 30) ++standard;
            if (bytes.size() >= 12 && static_cast<unsigned char>(bytes[10]) == 176 && static_cast<unsigned char>(bytes[11]) == 255) ++automatic;
            if (bytes.size() >= 2 && (static_cast<unsigned char>(bytes[1]) & 4)) ++keep;
            if (!bytes.empty() && (static_cast<unsigned char>(bytes[0]) & 1)) continue;
            document.set_para_format(paragraph,paragraph_change(bytes,ParagraphField::Before,360));
            require(document.paragraph_data(paragraph).char_formats == before[paragraph].char_formats, "sample character properties unaffected");
        }
        size_t lost = 0;
        const auto saved = format_word(document,info,lost);
        WordInfo reloaded_info;
        const auto reloaded = parse_word(saved,reloaded_info);
        require(!lost && contents(reloaded) == contents(document), "edited sample keeps all paragraph bytes on save");
    }
    require(standard && automatic && keep, "samples exercise direct standard, Auto and keep flag");
}
// A styled paragraph is refused atomically, rather than silently detaching its style.
void styled_paragraphs() {
    ParagraphData styled{U"styled",{}, {},FormatBytes("\x3d\0\x1e",3)};
    TestFile file("styled");
    size_t lost = 0;
    write_file(file.path,format_word(Document(std::vector<ParagraphData>{styled}),{},lost));
    Editor editor;
    editor.load(file.path);
    const auto before = contents(editor.document());
    bool rejected = false;
    try { editor.format_paragraph(patch(ParagraphField::Left,720)); } catch (const std::invalid_argument&) { rejected = true; }
    require(rejected && contents(editor.document()) == before && !editor.can_undo(), "styled edit refused without mutation");
}

// All tab commands preserve opaque descriptors, unrelated properties and one-step history.
void tabs_operations() {
    FormatBytes opaque(108,'\0');
    opaque[0]=60; opaque[2]=30; opaque[10]=static_cast<char>(240);
    opaque[22]=static_cast<char>(208); opaque[23]=2; // 720 twips, independent of the encoder.
    opaque[24]=static_cast<char>(0xE2); opaque[25]=',';
    opaque[102]=42; opaque[107]=17;
    const auto changed=tabs_change(opaque,{{TabEdit::Set,720,{},1,3}});
    for (size_t byte=0;byte<opaque.size();++byte)
        if (byte!=24) require(changed[byte]==opaque[byte],"tab edit preserves unrelated bytes");
    require(static_cast<unsigned char>(changed[24])==0xF9,"kind and leader preserve reserved bits");
    const auto moved=tabs_change(changed,{{TabEdit::Set,1440,720,{},{}}});
    require(moved[25]==',' && moved[24]==changed[24] && moved[102]==42,"moving preserves descriptor and positioning tail");
    require(tab_states({moved}).front().position==1440,"moved tab position");
    const auto cleared=tabs_change(moved,{{TabEdit::Clear,1440,{},{},{}}});
    require(tab_states({cleared}).empty() && cleared[25]==',',"clear retains unused terminator metadata");
    require(tabs_change(opaque,{{TabEdit::Set,720,{},2,0}})==opaque,"unchanged tab edit preserves prefix");
    require(tabs_change({},{{TabEdit::ClearAll,0,{},{},{}}}).empty(),"empty clear all is a no-op");
    const auto left=tabs_change({},{{TabEdit::Set,720,{},0,0},{TabEdit::Set,1440,{},2,1}});
    const auto right=tabs_change({},{{TabEdit::Set,720,{},3,2}});
    const auto mixed=tab_states({left,right});
    require(mixed.size()==2 && !mixed[0].kind && !mixed[0].leader && !mixed[1].kind,"missing and differing stops are mixed");
    const auto leader_only=tabs_change(right,{{TabEdit::Set,720,{},{},3}});
    require(tab_states({leader_only})[0].kind==3 && tab_states({leader_only})[0].leader==3,"leader-only change retains kind");
    FormatBytes full;
    for (int position=1;position<=19;++position) full=tabs_change(full,{{TabEdit::Set,position*144,{},0,0}});
    bool rejected=false;
    try { tabs_change(full,{{TabEdit::Set,3000,{},0,0}}); } catch (const std::invalid_argument&) { rejected=true; }
    require(rejected && tab_states({full}).size()==19,"nineteen-stop limit");
    rejected=false;
    try { tabs_change(left,{{TabEdit::Set,1440,720,{},{}}}); } catch (const std::invalid_argument&) { rejected=true; }
    require(rejected,"moving onto an existing stop is refused");
    for (int position : {0,-1,65536}) {
        rejected=false;
        try { tabs_change({},{{TabEdit::Set,position,{},0,0}}); } catch (const std::invalid_argument&) { rejected=true; }
        require(rejected,"tab position bounds");
    }
    Editor editor;
    type_paragraphs(editor,U"first\t12.34\nsecond\ttext");
    editor.select_all();
    const std::vector<std::vector<TabEdit>> operations={
        {{TabEdit::Set,720,{},0,0},{TabEdit::Set,1440,{},3,1}},
        {{TabEdit::Set,720,{},2,3}}, {{TabEdit::Set,2160,1440,1,{}}},
        {{TabEdit::Clear,720,{},{},{}}}, {{TabEdit::ClearAll,0,{},{},{}}}};
    for (const auto& operation:operations) {
        const auto before=contents(editor.document());
        editor.format_tabs(operation);
        const auto after=contents(editor.document());
        require(after!=before,"each tab operation applies");
        editor.undo(); require(contents(editor.document())==before,"each tab operation undoes once");
        editor.redo(); require(contents(editor.document())==after,"each tab operation redoes once");
    }
    editor.undo();
    const auto before=contents(editor.document());
    editor.format_tabs({{TabEdit::Set,2880,{},1,2}});
    TestFile file("tabs");
    editor.save(file.path,Editor::FileFormat::Word);
    Editor reloaded; require(reloaded.load(file.path).empty(),"tab file safely loads");
    require(contents(reloaded.document())==contents(editor.document()),"tabs save/reload retains exact properties");
    editor.undo(); require(contents(editor.document())==before,"tab save does not lose undo");
    // The samples are Microsoft's and not in the repository.
    if (!std::filesystem::exists(std::filesystem::path(EP_FORMAT_SAMPLES)/"WINNERS.DOC")) {
        std::cout << "SKIPPED: no Word sample with a table of tabs\n";
        return;
    }
    WordInfo info;
    auto sample=parse_word(read_file((std::filesystem::path(EP_FORMAT_SAMPLES)/"WINNERS.DOC").string()),info);
    size_t tabbed=0;
    while (tabbed<sample.size() && paragraph_layout(sample.para_format(tabbed)).tabs.size()<6) ++tabbed;
    require(tabbed<sample.size(),"sample exercises explicit tab table");
    sample.set_para_format(tabbed,tabs_change(sample.para_format(tabbed),{{TabEdit::Set,720,{},2,3}}));
    size_t lost=0; WordInfo loaded_info;
    const auto saved=parse_word(format_word(sample,info,lost),loaded_info);
    require(!lost && contents(saved)==contents(sample),"edited Word sample tabs round trip");
}

// Explicit tab kinds affect text coordinates in both views and remain ruler marks.
void tabs_layout() {
    for (int view : {0,76}) for (unsigned kind=0;kind<4;++kind) {
        Editor editor;
        editor.type(U"a\t12.34");
        editor.view_width(view);
        editor.format_tabs({{TabEdit::Set,1440,{},kind,kind}});
        const size_t expected=kind==0 ? 10 : kind==2 ? 5 : 8;
        require(editor.layout().column_of({0,2})==expected,"tab alignment visibly changes both views");
        require(ruler_text(65,editor.document().para_format(0))[10]==U"LCRD"[kind],"edited tab ruler mark");
        compare_layout(editor);
        editor.format_tabs({{TabEdit::ClearAll,0,{},{},{}}});
        require(editor.layout().column_of({0,2})==5,"clear all restores default tab movement");
    }
}

// What a press, a drag and a release on the ruler do to the stops.
void ruler_actions() {
    const auto mark = [](const FormatBytes& format, int cell) { return ruler_text(65, format)[static_cast<size_t>(cell)]; };
    const auto set = ruler_drag({}, 22, 22, false);
    require(set && set->position == 22 * kRulerCellTwips && set->kind == 0u && !set->previous_position, "a click sets a left stop");
    auto format = tabs_change({}, {*set, {TabEdit::Set, 5760, {}, 2, 1}});
    require(mark(format, 22) == U'L' && mark(format, 40) == U'R', "the marks stand where the stops are");
    require(!ruler_drag(format, 22, 22, false) && !ruler_drag(format, 22, 40, false) && !ruler_drag(format, 10, 40, false) &&
            !ruler_drag(format, 40, 0, false) && !ruler_drag(format, 10, 12, true), "nothing to change, or it would lose a stop");
    // A stop between two cells keeps its exact place until it is moved, and its kind and leader after that.
    format = tabs_change(format, {{TabEdit::Set, 5800, 5760, {}, {}}});
    const auto grabbed = stop_at_cell(format, 40);
    require(grabbed && grabbed->position == 5800, "a mark finds its stop between the cells");
    format = tabs_change(format, {*ruler_drag(format, 40, 50, false)});
    const auto moved = stop_at_cell(format, 50);
    require(moved && moved->position == 7200 && moved->kind == 2u && moved->leader == 1u && !stop_at_cell(format, 40), "a dragged stop keeps its kind");
    require(next_stop_cell(format, 0, 1) == 22 && next_stop_cell(format, 22, 1) == 50 && next_stop_cell(format, 50, -1) == 22 &&
            !next_stop_cell(format, 50, 1) && !next_stop_cell(format, 22, -1), "from stop to stop");
    format = tabs_change(format, {*ruler_drag(format, 50, 50, true)});
    require(!stop_at_cell(format, 50) && stop_at_cell(format, 22), "dragged off the ruler");
    // Whatever is dragged where, the mark ends up under the pointer.
    std::mt19937 random(0x52554C45);
    for (int step = 0; step < 3000; ++step) {
        const int from = 1 + static_cast<int>(random() % 63), to = 1 + static_cast<int>(random() % 63);
        const bool off = random() % 5 == 0, grabbed_one = stop_at_cell(format, from).has_value();
        const size_t before = tab_states({format}).size();
        const auto change = ruler_drag(format, from, to, off);
        if (!change || (before == 19 && change->action == TabEdit::Set && !grabbed_one)) continue;
        format = tabs_change(format, {*change});
        const size_t after = tab_states({format}).size();
        require(off ? after + 1 == before && !stop_at_cell(format, from) :
            stop_at_cell(format, to) && after == before + !grabbed_one, "a random drag");
    }
}

// Random mixed-target tab edits compare cached layout and saved data with full rebuilds.
void random_tabs() {
    std::mt19937 random(0x7AB5);
    for (int view : {0,76}) {
        Editor editor;
        type_paragraphs(editor,U"one\t12.34\ntwo\tword\nthree\t56.78\nfour\tlast");
        editor.view_width(view);
        for (size_t operation=0;operation<450;++operation) {
            const size_t first=random()%editor.document().size(), last=random()%editor.document().size();
            editor.place_cursor({first,0}); editor.place_cursor({last,0},true);
            const auto action=random()%7;
            TabEdit edit{action==0 ? TabEdit::ClearAll : action==1 ? TabEdit::Clear : TabEdit::Set,
                static_cast<int>(random()%18+1)*144,{}, {},{}};
            if (random()%2) edit.kind=random()%4;
            if (random()%2) edit.leader=random()%4;
            editor.format_tabs({edit});
            compare_layout(editor);
            if (operation%17==0) { editor.undo(); compare_layout(editor); editor.redo(); compare_layout(editor); }
            if (operation%53==0) {
                TestFile file("random-tabs"); editor.save(file.path,Editor::FileFormat::Word);
                Editor loaded; loaded.load(file.path);
                require(contents(loaded.document())==contents(editor.document()),"random tabs save/reload");
            }
        }
    }
}

// Borders retain unrelated masks and round-trip each edited field and both views.
void borders_operations() {
    const BorderPatch all={1,2,1,1,1,1,25,2,3};
    FormatBytes bytes(108,'\0'); bytes[0]=60; bytes[2]=30;
    bytes[16]=9; bytes[17]=static_cast<char>(128); bytes[18]=static_cast<char>(128); bytes[19]=static_cast<char>(139);
    bytes[102]=42;
    const auto changed=borders_change(bytes,all);
    require((static_cast<unsigned char>(changed[16])&15)==9 && (static_cast<unsigned char>(changed[17])&128)==128 &&
        (static_cast<unsigned char>(changed[18])&128)==128 && (static_cast<unsigned char>(changed[19])&143)==139,"border reserved and position bits survive");
    for(size_t byte=0;byte<bytes.size();++byte)
        if(byte<16 || byte>19) require(changed[byte]==bytes[byte],"unrelated paragraph bytes survive borders");
    BorderPatch one_side; one_side[2]=0;
    const auto sides=borders_change(changed,one_side);
    require(border_value(sides,BorderField::Type)==2 && border_value(sides,BorderField::Left)==0 && border_value(sides,BorderField::Right)==1,"box side edit retains other sides");
    const auto bare_box=borders_change({},BorderPatch{1});
    const auto custom_box=borders_change(bare_box,BorderPatch{2});
    require(border_value(custom_box,BorderField::Left)==1 && border_value(custom_box,BorderField::Below)==1,"choosing custom sides retains the visible box");
    BorderPatch same_side; same_side[2]=1;
    require(borders_change(bare_box,same_side)==bare_box,"unchanged box side preserves exact prefix");
    for(int invalid : {-1,101}) require(!border_value_valid(BorderField::Shading,invalid),"shading bounds");
    for(int view : {0,76}) {
        Editor editor; type_paragraphs(editor,U"one\ntwo\nthree"); editor.view_width(view);
        editor.place_cursor({0,0}); editor.format_borders(all); editor.select_all();
        const auto mixed=editor.border_values();
        for(const auto& field:mixed) require(!field,"every differing border field is mixed");
        for(size_t field=0;field<all.size();++field) {
            BorderPatch patch; patch[field]=all[field];
            const auto before=contents(editor.document()); editor.format_borders(patch);
            const auto after=contents(editor.document());
            editor.undo(); require(contents(editor.document())==before,"border field undo");
            editor.redo(); require(contents(editor.document())==after,"border field redo");
            compare_layout(editor); editor.undo();
        }
        editor.format_borders(all);
        const auto& lines=editor.layout().lines();
        require(lines.front().border_rule==ParagraphLayout::BorderAbove && lines.back().border_rule==ParagraphLayout::BorderBelow,"border outlines appear in both views");
        TestFile file("borders"); editor.save(file.path,Editor::FileFormat::Word);
        Editor loaded; require(loaded.load(file.path).empty(),"border output loads without limitations");
        require(contents(loaded.document())==contents(editor.document()),"border properties save/reload");
    }
    // The samples are Microsoft's and not in the repository.
    if (!std::filesystem::exists(std::filesystem::path(EP_FORMAT_SAMPLES)/"NEWS.DOC")) {
        std::cout << "SKIPPED: no Word sample with borders\n";
        return;
    }
    WordInfo info;
    auto sample=parse_word(read_file((std::filesystem::path(EP_FORMAT_SAMPLES)/"NEWS.DOC").string()),info);
    size_t decorated=0;
    for(size_t paragraph=0;paragraph<sample.size();++paragraph)
        if(paragraph_layout(sample.para_format(paragraph)).border_type) {
            ++decorated;
            sample.set_para_format(paragraph,borders_change(sample.para_format(paragraph),all));
        }
    require(decorated>0,"sample proves stored borders");
    size_t lost=0; WordInfo loaded_info;
    const auto saved=parse_word(format_word(sample,info,lost),loaded_info);
    require(!lost && contents(saved)==contents(sample),"sample borders round trip");
}

// Random selected border/shading edits, undo and redo must agree with a full rebuild.
void random_borders() {
    std::mt19937 random(0xB04DE4);
    for(int view : {0,76}) {
        Editor editor; type_paragraphs(editor,U"one two three\ntwo\nthree words\nfour\nfive words here"); editor.view_width(view);
        for(size_t operation=0;operation<400;++operation) {
            const size_t first=random()%editor.document().size(), last=random()%editor.document().size();
            editor.place_cursor({first,0}); editor.place_cursor({last,0},true);
            BorderPatch patch;
            const size_t field=random()%patch.size();
            patch[field]=static_cast<int>(random()%(field==0 ? 3 : field==1 ? 4 : field==6 ? 101 : field>=7 ? 8 : 2));
            editor.format_borders(patch); compare_layout(editor);
            if(operation%17==0) { editor.undo(); compare_layout(editor); editor.redo(); compare_layout(editor); }
        }
    }
}
} // namespace

// A separate CTest target keeps this feature's evidence independent of the older suite.
// Run Header/Footer behavior with the other Format operations.
void format_header_footer_tests();
int main() {
    try {
        format_header_footer_tests();
        format_margins_tests();
        format_section_tests();
        measurements(); property_bytes(); every_field_history(); selection_and_history(); saved_properties();
        keep_pagination(); page_field_keeps(); visible_measurements(); random_operations(); random_documents(); styled_paragraphs(); sample_evidence();
        tabs_operations(); tabs_layout(); ruler_actions(); random_tabs(); borders_operations(); random_borders();
        std::cout << "Format tests passed\n";
    } catch (const std::exception& error) {
        std::cout << "Format tests: " << error.what() << '\n';
        return 1;
    }
}
