// Both entry points use the same core operation; only selection presentation differs.
#include "ui/screen_parts.hpp"
#include "ui/style_list.hpp"
#include "ui/mouse_furniture.hpp"
#include "core/utf8.hpp"

namespace ep {
// The modal list shows the selected style's full description and supports typed style keys.
void Screen::apply_styles_dialog() {
    const auto sheet = editor_.document().display_sheet();
    const auto code = ui::style_list(redraw(),"Apply Style",*sheet,editor_.paragraph_style_code());
    if (!code) return;
    try { editor_.apply_style(*code); screen_valid_=false; }
    catch (const std::exception& error) { ui::ask(redraw(),"Apply Style",message_lines(error.what()),{"OK"}); }
}

// The status bar's compact picker accepts either a listed entry or a typed sheet key.
void Screen::style_dropdown() {
    const auto sheet = editor_.document().display_sheet();
    if (sheet->styles.empty()) { apply_styles_dialog(); return; }
    std::vector<std::string> names;
    int selected = 0;
    for (const auto& style : sheet->styles) {
        if (style.code==editor_.paragraph_style_code()) selected=static_cast<int>(names.size());
        names.push_back(style_name(style.code)+" ("+style.key+") "+to_utf8(style.remark));
    }
    const auto field=ui::status_style_box(ui::status_style_area(geometry().status_row,COLS));
    auto choice=ui::drop_list(field,names,selected,
        [&](const std::string& key) { return sheet->find_key(key)!=nullptr; });
    if (!choice) return;
    const auto* style = choice->entry >= 0 ? &sheet->styles[static_cast<size_t>(choice->entry)] : sheet->find_key(choice->typed);
    if (!style) return;
    try { editor_.apply_style(style->code); screen_valid_=false; }
    catch (const std::exception& error) { ui::ask(redraw(),"Apply Style",message_lines(error.what()),{"OK"}); }
}
} // namespace ep
