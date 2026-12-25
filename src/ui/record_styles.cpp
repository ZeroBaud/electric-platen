// Record uses the common form and records cursor formatting without applying a new reference.
#include "ui/screen_parts.hpp"
#include "ui/form_dialog.hpp"
#include "core/utf8.hpp"

namespace ep {
namespace {
// Convert the displayed fixed Word name back to its established code.
int named_code(const std::string& name) {
    for (int code=0; code<128; ++code) if (!name.empty() && style_name(code)==name) return code;
    return -1;
}
// The code ranges are supplied by the existing sheet model.
std::vector<std::string> names_for(StyleKind kind) {
    std::vector<std::string> names;
    for (int code=0; code<128; ++code) {
        Style style; style.code=code;
        if (style.kind()==kind && !style_name(code).empty()) names.push_back(style_name(code));
    }
    return names;
}
// Define's Add starts from documented defaults, even if the cursor has an unresolved reference.
Style blank_definition(int code, const std::string& key, const std::u32string& remark) {
    Style style{code,key,remark,FormatBytes(1,'\0'),{}};
    if (style.kind()==StyleKind::Paragraph) {
        style.paragraph=paragraph_prefix({},108);
        style.paragraph[0]=static_cast<char>(code*2); style.paragraph[2]=static_cast<char>(code);
    } else if (style.kind()==StyleKind::Section) {
        SectionProperties properties; properties.style=static_cast<unsigned>(code);
        style.paragraph=encode_section(properties);
    }
    return style;
}
// Choices are deliberately independent of the enum's underlying numeric values.
StyleKind kind_named(const std::string& name) {
    return name=="Character" ? StyleKind::Character : name=="Section" ? StyleKind::Section : StyleKind::Paragraph;
}
}

// Kind changes offer its next free name; replacing an existing style requires confirmation.
void Screen::record_styles_dialog(bool blank) {
    const std::string title=blank ? "Add Style" : "Record Style";
    if (!editor_.document().display_sheet()) { ui::ask(redraw(),title,{"Attach a style sheet first."},{"OK"}); return; }
    try {
        const auto initial=StyleKind::Paragraph;
        int initial_code=30;
        try { initial_code=editor_.next_free_style(initial); } catch (const std::exception&) {}
        std::vector<ui::FormField> fields{
            {"Kind","Paragraph",{"Character","Paragraph","Section"},{},false},
            {"Style name",style_name(initial_code),names_for(initial),{},false},
            {"Key","",{},[](const std::string& text) { return text.size()<=2; }},
            {"Remark","",{},[](const std::string& text) { return from_utf8(text).size()<=28; }}
        };
        fields[2].max_length=2; fields[3].max_length=28;
        ui::FormExtras extras;
        extras.changed=[&](auto& draft,size_t field) {
            if (field!=0) return;
            const auto kind=kind_named(draft[0].value);
            draft[1].choices=names_for(kind);
            try { draft[1].value=style_name(editor_.next_free_style(kind)); }
            catch (const std::exception&) { draft[1].value=draft[1].choices.front(); }
        };
        std::string note="The formatting here can't be recorded. Move the cursor and try again.";
        try { note=style_description(blank ? blank_definition(initial_code,"",{}) : editor_.style_at_cursor(initial_code,"",{})); }
        catch (const std::invalid_argument&) {}
        if (!ui::form_dialog(redraw(),title,fields,note,extras)) return;
        const int code=named_code(fields[1].value);
        if (editor_.document().display_sheet()->find(code) &&
            ui::ask(redraw(),"Replace Style",{"Replace "+style_name(code)+(blank ? " with a plain style?" : " with the cursor's formatting?")},{"OK","Cancel"})!=0) return;
        const auto recorded=blank ? blank_definition(code,fields[2].value,from_utf8(fields[3].value)) :
            editor_.style_at_cursor(code,fields[2].value,from_utf8(fields[3].value));
        if (ui::ask(redraw(),(blank ? "Add " : "Record ")+style_name(code),message_lines(style_description(recorded)),{blank ? "Add" : "Record","Cancel"})!=0) return;
        editor_.put_style(recorded);
        screen_valid_=false;
        message((blank ? "Added " : "Recorded ")+style_name(code)+"; the sheet has unsaved changes.");
    } catch (const std::exception& error) { ui::ask(redraw(),title,message_lines(error.what()),{"OK"}); }
}
} // namespace ep
