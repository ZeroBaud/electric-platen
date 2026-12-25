// Applying styles must preserve references through typing, history and serialization.
#include "core/editor.hpp"
#include "core/style_sheet.hpp"
#include <stdexcept>
namespace {
// Label failures independently of assertions, including optimized builds.
void require(bool condition) { if (!condition) throw std::runtime_error("Style application regression"); }
}
// Exercise both views through the same public editor commands.
void style_application_tests() {
    for (int width : {0,76}) {
        ep::Editor editor;
        editor.type(U"first"); editor.enter(); editor.type(U"second");
        auto sheet=std::make_shared<ep::StyleSheet>();
        sheet->styles.push_back({36,"P6",U"Indented",{},ep::paragraph_change({},ep::ParagraphField::Left,720)});
        sheet->styles.push_back({1,"ST",U"Strong",ep::character_change({},ep::CharacterField::Bold,1),{}});
        sheet->styles.push_back({88,"H1",U"Heading",{},ep::paragraph_change({},ep::ParagraphField::Alignment,1)});
        editor.attach_style_sheet("folder/own.sty",sheet); editor.view_width(width);
        editor.select_all(); editor.apply_style(36);
        require(editor.document().para_format(0)==ep::FormatBytes("\x49",1));
        require(editor.document().para_format(1)==ep::FormatBytes("\x49",1));
        editor.undo(); require(editor.document().para_format(0).empty()); editor.redo();
        editor.place_cursor({0,0}); editor.place_cursor({0,3},true); editor.apply_style(1);
        require(editor.document().char_format(0,0)==ep::FormatBytes("\x03",1));
        editor.undo(); require(editor.document().char_format(0,0).empty()); editor.redo();
        editor.place_cursor({1,2}); editor.apply_style(1);
        require(ep::character_value(editor.current_display_format(),ep::CharacterField::Bold));
        editor.undo(); require(editor.current_format().empty()); editor.redo();
        editor.type(U"!"); require(editor.document().char_format(1,2)==ep::FormatBytes("\x03",1));
        editor.apply_style(88); require(editor.document().para_format(1)==ep::FormatBytes("\xB1\0\x1E\x01",4));
        size_t lost=0; ep::WordInfo info; info.style_sheet_name=editor.attached_style_name();
        const auto copy=ep::parse_word(ep::format_word(editor.document(),info,lost),info);
        require(copy.para_format(1)==editor.document().para_format(1));
        require(copy.char_format(1,2)==ep::FormatBytes("\x03",1));
        require(info.style_sheet_name=="folder\\own.sty");
        require(!ep::style_description(sheet->styles[0]).empty());
        // Only what differs from the standard is named.
        const ep::Style plain{30,"N",U"Normal",{},{}}, strong{1,"ST",U"Strong",ep::character_change({},ep::CharacterField::Bold,1),{}};
        require(ep::style_description(plain)=="Paragraph: 12 pt, left aligned.");
        require(ep::style_description(strong)=="Character: 12 pt, bold.");
        // Automatic spacing is a mark in the file, not a distance.
        const auto spaced=[](int twips) {
            return ep::style_description({30,"N",U"Normal",{},ep::paragraph_change({},ep::ParagraphField::Spacing,twips)});
        };
        require(spaced(240)=="Paragraph: 12 pt, left aligned.");
        require(spaced(-80)=="Paragraph: 12 pt, left aligned, automatic line spacing.");
        require(spaced(480)=="Paragraph: 12 pt, left aligned, line spacing 24 pt.");
    }
    ep::Editor pending;
    auto sheet=std::make_shared<ep::StyleSheet>();
    sheet->styles.push_back({1,"ST",U"Strong",ep::character_change({},ep::CharacterField::Bold,1),{}});
    ep::SectionProperties section_style;
    section_style.style=106; section_style.columns=2; section_style.column_width=4000;
    sheet->styles.push_back({106,"S",U"Section",{},ep::encode_section(section_style)});
    pending.attach_style_sheet("OWN.STY",sheet);
    pending.apply_style(1); pending.format_character(ep::CharacterField::Italic,1); pending.type(U"x");
    const auto& letters=pending.document().char_format(0,0);
    require(letters.size()==6 && static_cast<unsigned char>(letters[0])==2);
    require(ep::character_value(letters,ep::CharacterField::Bold) && ep::character_value(letters,ep::CharacterField::Italic));
    pending.apply_style(106);
    require(pending.document().final_section.styled && pending.document().final_section.style==106);
    ep::SectionProperties reference; reference.styled=true; reference.style=106;
    require(pending.document().final_section==reference);
    require(pending.document().shown_final_section().column_width==4000);
    pending.undo(); require(!pending.document().has_final_section); pending.redo();
    size_t lost=0; ep::WordInfo information;
    const auto copy=ep::parse_word(ep::format_word(pending.document(),{},lost),information);
    require(copy.final_section.styled && copy.final_section.style==106);

}
