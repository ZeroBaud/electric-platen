// Define Styles uses ordinary modal lists and forms, with live changes in sheet history.
#include "ui/screen_parts.hpp"
#include "ui/style_list.hpp"
#include "ui/style_forms.hpp"
#include "ui/form_dialog.hpp"
#include "core/utf8.hpp"
#include <filesystem>

namespace ep {
namespace {
// Unknown numbered styles keep an honest numeric label instead of an invented Word name.
std::string definition_name(const Style& style) {
    const auto name=style_name(style.code);
    return name.empty() ? "Style "+std::to_string(style.code) : name;
}
// Nested forms affect a local copy; canceling this outer form discards every staged change.
std::optional<Style> change_definition(const ui::Redraw& redraw, const Style& original, Editor& editor, const PrinterDescription& printer) {
    auto draft=original;
    std::vector<ui::FormField> fields{
        {"Key",draft.key,{},[](const std::string& value) { return value.size()<=2; }},
        {"Remark",to_utf8(draft.remark),{},[](const std::string& value) { return from_utf8(value).size()<=28; }}
    };
    fields[0].max_length=2; fields[1].max_length=28;
    ui::FormExtras extras;
    if (draft.kind()!=StyleKind::Section) extras.buttons.push_back({"&Letters",[&](auto&)->std::string {
        try { style_letters_form(redraw,draft,printer); return {}; } catch (const std::exception& error) { return error.what(); }
    }});
    extras.buttons.push_back({draft.kind()==StyleKind::Section ? "&Section" : "&Paragraph",[&](auto&)->std::string {
        try {
            if (draft.kind()==StyleKind::Section) style_section_form(redraw,draft);
            else if (draft.kind()==StyleKind::Paragraph) style_paragraph_form(redraw,draft);
            else return "Character styles have letter properties only.";
            return {};
        } catch (const std::exception& error) { return error.what(); }
    }});
    // Character definitions need no disabled paragraph button.
    if (draft.kind()==StyleKind::Character) extras.buttons.pop_back();
    extras.buttons.push_back({"C&ursor",[&](auto&)->std::string {
        try {
            const auto captured=editor.style_at_cursor(draft.code,draft.key,draft.remark);
            draft.characters=captured.characters; draft.paragraph=captured.paragraph; return {};
        } catch (const std::exception& error) { return error.what(); }
    }});
    if (!ui::form_dialog(redraw,"Change "+definition_name(draft),fields,
        "Cursor takes the formatting where the cursor stands.",extras)) return {};
    draft.key=fields[0].value; draft.remark=from_utf8(fields[1].value);
    return draft;
}
}

// Word's own style names are fixed; the remark is the label people choose, and Change edits it.
void Screen::define_styles_dialog() {
    if (!editor_.document().display_sheet()) { ui::ask(redraw(),"Define Styles",{"Attach a style sheet first."},{"OK"}); return; }
    int selected=editor_.paragraph_style_code();
    bool choose=true;
    while (true) {
        auto sheet=editor_.document().display_sheet();
        if (choose && !sheet->styles.empty()) {
            const auto code=ui::style_list(redraw(),"Define Styles",*sheet,selected);
            if (!code) { if (confirm_sheet_discard()) return; choose=false; continue; }
            selected=*code;
        }
        choose=false;
        const auto* style=sheet->find(selected);
        std::vector<std::string> lines;
        if (style) {
            lines=message_lines(style_description(*style));
            lines.insert(lines.begin(),definition_name(*style)+" ("+style->key+") "+to_utf8(style->remark));
        } else lines={"This sheet has no styles yet. Choose Add to make one."};
        lines.insert(lines.begin(),"Sheet: "+editor_.attached_style_name());
        if (!editor_.dirty_style_sheets().empty()) lines.push_back("Some style sheets have unsaved changes.");
        const int action=ui::ask(redraw(),"Define Styles",lines,{"&List","&Add","&Change","&Delete","&Save","Cl&ose"});
        if (action<0 || action==5) { if (confirm_sheet_discard()) return; continue; }
        try {
            if (action==0) { choose=true; continue; }
            if (action==1) {
                const size_t count=sheet->styles.size();
                record_styles_dialog(true);
                sheet=editor_.document().display_sheet();
                if (sheet->styles.size()>count) selected=sheet->styles.back().code;
                choose=true; continue;
            }
            if (action==4) { editor_.save_style_sheet(); message("Style sheet saved."); continue; }
            if (!style) throw std::invalid_argument("Choose a style from the list first.");
            if (action==2) {
                // A refused key or remark reopens the box with everything else still changed.
                auto draft=change_definition(redraw(),*style,editor_,printer_);
                while (draft) {
                    try { editor_.put_style(*draft); break; }
                    catch (const std::exception& error) { ui::ask(redraw(),"Define Styles",message_lines(error.what()),{"OK"}); }
                    draft=change_definition(redraw(),*draft,editor_,printer_);
                }
            } else if (action==3) {
                if (editor_.style_in_use(style->code)) throw std::invalid_argument("This style is in use. Give that text another style before deleting it.");
                if (ui::ask(redraw(),"Delete Style",{"Delete "+definition_name(*style)+"?","Other documents that use this sheet may still need it."},{"Delete","Cancel"},1)==0) {
                    editor_.delete_style(style->code);
                    const auto current=editor_.document().display_sheet();
                    selected=current->styles.empty() ? -1 : current->styles.front().code;
                }
            }
            screen_valid_=false; choose=true;
        } catch (const std::exception& error) { ui::ask(redraw(),"Define Styles",message_lines(error.what()),{"OK"}); }
    }
}
} // namespace ep
