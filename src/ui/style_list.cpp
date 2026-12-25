// Modal selection uses the same logical keys and mouse capture as other dialogs.
#include "ui/style_list.hpp"
#include "ui/tui_parts.hpp"
#include "core/utf8.hpp"
#include <algorithm>
#include <cctype>

namespace ep::ui {
// Lists the sheet's styles over a description of the chosen one; returns the style's number.
std::optional<int> style_list(const Redraw& redraw, const std::string& title, const StyleSheet& sheet, int code) {
    if (sheet.styles.empty()) { ask(redraw, title, {"The sheet has no styles. Use Record Style to add one."}, {"OK"}); return {}; }
    int selected = 0, scroll = 0, focus = 0;
    for (size_t index = 0; index < sheet.styles.size(); ++index)
        if (sheet.styles[index].code == code) selected = static_cast<int>(index);
    std::string typed;
    MouseButton capture;
    while (true) {
        redraw();
        const int width = std::min(COLS-2, 76), height = std::min(LINES-2, 22);
        const int top = (LINES-height)/2, left = (COLS-width)/2, visible = height-10;
        scroll = std::clamp(scroll, std::max(0,selected-visible+1), selected);
        box(top,left,height,width,DIALOG,title);
        attrset(attribute(DIALOG));
        text(top+1,left+3,"Name (key) and remark",width-6);
        for (int row = 0; row < visible && scroll+row < static_cast<int>(sheet.styles.size()); ++row) {
            const auto& style = sheet.styles[static_cast<size_t>(scroll+row)];
            fill(top+2+row,left+2,1,width-4,selected==scroll+row && focus==0 ? BUTTON_SEL : FIELD);
            attrset(attribute(selected==scroll+row && focus==0 ? BUTTON_SEL : FIELD));
            text(top+2+row,left+3,style_name(style.code)+" ("+style.key+") "+to_utf8(style.remark),width-6);
        }
        attrset(attribute(DIALOG));
        // The description breaks between words; four rows hold the longest one.
        std::string description = style_description(sheet.styles[static_cast<size_t>(selected)]);
        for (int row = 0; row < 4 && !description.empty(); ++row) {
            size_t length = std::min(description.size(), static_cast<size_t>(width-6));
            if (length < description.size())
                if (const size_t space = description.rfind(' ', length); space != std::string::npos && space > 0) length = space;
            text(top+height-7+row,left+3,description.substr(0,length),width-6);
            description.erase(0, std::min(description.size(), length+1));
        }
        buttons_row(top+height-2,left,width,{"&OK","&Cancel"},focus-1);
        hint_line("Up/Down  Style    Type its key    Tab  Next    Enter  OK    Esc  Cancel");
        curs_set(0); refresh();
        wint_t key = 0; int status = 0; auto input = read_dialog_key(status,key);
        if (status == KEY_CODE_YES && key == KEY_RESIZE) continue;
        if (status == KEY_CODE_YES && key == KEY_MOUSE) {
            auto event = read_mouse(); if (!event) continue;
            if (event->kind == MouseKind::WheelUp || event->kind == MouseKind::WheelDown) {
                selected = std::clamp(selected+(event->kind==MouseKind::WheelUp ? -3 : 3),0,static_cast<int>(sheet.styles.size())-1); continue;
            }
            int hit = -1;
            if (event->row >= top+2 && event->row < top+2+visible && event->column >= left+2 && event->column < left+width-2)
                hit = scroll+event->row-top-2;
            const auto buttons = button_areas(top+height-2,left,width,{"&OK","&Cancel"});
            for (size_t button = 0; button < buttons.size(); ++button)
                if (buttons[button].contains(event->row,event->column)) hit = 1000+static_cast<int>(button);
            const int clicked = capture.update(*event,hit);
            if (hit >= 0 && hit < static_cast<int>(sheet.styles.size()) && event->kind == MouseKind::Press) { selected=hit; focus=0; }
            if (clicked==1000) { curs_set(1); return sheet.styles[static_cast<size_t>(selected)].code; }
            if (clicked==1001) { curs_set(1); return {}; }
            continue;
        }
        const auto action = dialog_action(input,focus==0,focus>0);
        if (action==DialogAction::Shortcut) {
            if (shortcut_lower(key)==L'c') { curs_set(1); return {}; }
            if (shortcut_lower(key)==L'o') { curs_set(1); return sheet.styles[static_cast<size_t>(selected)].code; }
        }
        if (is_backspace(status,key)) { if (!typed.empty()) typed.pop_back(); continue; }
        if (focus>0 && status==KEY_CODE_YES && (key==KEY_LEFT || key==KEY_RIGHT)) { focus=3-focus; continue; }
        if (action==DialogAction::Cancel) { curs_set(1); return {}; }
        if (action==DialogAction::Accept) { curs_set(1); return focus==2 ? std::optional<int>{} : sheet.styles[static_cast<size_t>(selected)].code; }
        if (action==DialogAction::Next) { focus=(focus+1)%3; typed.clear(); continue; }
        if (action==DialogAction::Previous) { focus=(focus+2)%3; typed.clear(); continue; }
        if (focus==0 && status==KEY_CODE_YES) {
            if (key==KEY_UP) --selected; else if (key==KEY_DOWN) ++selected;
            else if (key==KEY_HOME) selected=0; else if (key==KEY_END) selected=static_cast<int>(sheet.styles.size())-1;
            else if (key==KEY_PPAGE) selected-=visible; else if (key==KEY_NPAGE) selected+=visible;
            selected=std::clamp(selected,0,static_cast<int>(sheet.styles.size())-1); typed.clear();
        } else if (focus==0 && !input.alt && status==OK && key>=33 && key<=126) {
            typed += static_cast<char>(key);
            if (typed.size()>2) typed.erase(0,typed.size()-2);
            if (const auto* found = sheet.find_key(typed)) {
                selected=static_cast<int>(found-sheet.styles.data());
            } else if (typed.size()==2) {
                typed.erase(0,1);
                if (const auto* found = sheet.find_key(typed)) selected=static_cast<int>(found-sheet.styles.data());
            }
        }
    }
}
} // namespace ep::ui
