// Every normal way to leave a document or its sheet shares this decision point.
#include "ui/screen_parts.hpp"
#include <filesystem>

namespace ep {
// No acknowledges the exact working version; Cancel keeps the editor and all sheets open.
bool Screen::confirm_sheet_discard() {
    for (const auto& session : editor_.dirty_style_sheets()) {
        const auto name=std::filesystem::path(session->path).filename().string();
        const int choice=ui::ask(redraw(),"Style Sheet",{"Save changes to "+name+"?"},{"Yes","No","Cancel"});
        if (choice<0 || choice==2) return false;
        if (choice==1) { editor_.decline_style_save(session); continue; }
        try { editor_.save_style_sheet(session); }
        catch (const std::exception& error) {
            ui::ask(redraw(),"Save Style Sheet",message_lines(error.what()),{"OK"}); return false;
        }
    }
    return true;
}
} // namespace ep
