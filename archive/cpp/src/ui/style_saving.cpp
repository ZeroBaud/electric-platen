// Every normal way to leave a document or its sheet shares this decision point.
#include "ui/screen_parts.hpp"
#include "core/file_browser.hpp"
#include "core/style_sheet.hpp"
#include <filesystem>

namespace ep {
namespace {
const char* const kOthersChange = "Other documents that use it will change too.";
std::string file_name(const std::string& path) { return std::filesystem::path(path).filename().string(); }
}

// Only a sheet that nothing used goes away again, so looking at the styles never changes a document.
void Screen::with_styles(const std::string& title, const std::function<void()>& action) {
    const bool lent = !editor_.document().display_sheet();
    if (lent) {
        const auto& name = editor_.attached_style_name();
        if (!name.empty() && !is_normal_sheet_name(name) &&
            ui::ask(redraw(), title, {"The style sheet " + name + " can't be read.", "Use the Normal style sheet instead?"},
                    {"Use Normal", "Cancel"}, 1) != 0) return;
        try { editor_.attach_normal_sheet(); }
        catch (const std::exception& error) { ui::ask(redraw(), title, message_lines(error.what()), {"OK"}); return; }
        screen_valid_ = false;
    }
    action();
    if (lent) { editor_.drop_unused_attachment(); screen_valid_ = false; }
}

// Use a relative name when possible; the Word header has only 65 name bytes.
std::string Screen::sheet_name_for(const std::string& path) const {
    if (path == editor_.normal_sheet_path()) return "NORMAL.STY";
    const auto folder = editor_.filename().empty() ? std::filesystem::current_path() : containing_folder(full_path(editor_.filename()));
    return name_from_folder(path, folder).string();
}

bool Screen::save_styles_as(const std::shared_ptr<StyleSession>& session) {
    const auto chosen = ui::file_dialog(redraw(), "Save Styles As", "", nullptr, &last_folder_, starting_folder_);
    if (!chosen) return false;
    std::string path = full_path(*chosen).lexically_normal().string();
    const bool normal = is_normal_sheet_name(path);
    // Normal has one place, unless this folder already has a sheet of that name.
    if (normal && !std::filesystem::exists(path) && !editor_.normal_sheet_path().empty()) path = editor_.normal_sheet_path();
    if (normal) {
        if (ui::ask(redraw(), "Save Styles As", {"This changes the Normal style sheet.", kOthersChange},
                    {"Change Normal", "Cancel"}, 1) != 0) return false;
    } else if (std::filesystem::exists(path) &&
               ui::ask(redraw(), "Save Styles As", {file_name(path) + " already exists. Replace it?", kOthersChange},
                       {"Replace", "Cancel"}, 1) != 0) return false;
    try {
        editor_.save_style_sheet_as(session, sheet_name_for(path), path);
        screen_valid_ = false;
        message("Styles saved in " + file_name(path));
        return true;
    } catch (const std::exception& error) {
        ui::ask(redraw(), "Save Styles As", message_lines(error.what()), {"OK"});
        return false;
    }
}

bool Screen::save_styles(const std::shared_ptr<StyleSession>& session) {
    const std::string path = session ? session->path : editor_.attached_sheet_path();
    if (is_normal_sheet_name(path)) {
        if (ui::ask(redraw(), "Save Styles", {"The Normal style sheet stays as it is.", "Save these styles as a new sheet?"},
                    {"Save as new", "Cancel"}) != 0) return false;
        return save_styles_as(session);
    }
    const int choice = ui::ask(redraw(), "Save Styles", {"Update " + file_name(path) + "?", kOthersChange},
                               {"&Update", "&Save as new", "Cancel"});
    if (choice == 1) return save_styles_as(session);
    if (choice != 0) return false;
    try { editor_.save_style_sheet(session); message("Styles saved in " + file_name(path)); return true; }
    catch (const std::exception& error) {
        ui::ask(redraw(), "Save Styles", message_lines(error.what()), {"OK"});
        return false;
    }
}

// Don't save acknowledges the exact working version; Cancel keeps the editor and all sheets open.
bool Screen::confirm_sheet_discard() {
    for (const auto& session : editor_.dirty_style_sheets()) {
        if (is_normal_sheet_name(session->path)) {
            const int choice = ui::ask(redraw(), "Style Sheet", {"You changed the styles. The Normal sheet itself stays as it is.",
                "Save your changes as a new style sheet?"}, {"&Save as new", "&Don't save", "Cancel"});
            if (choice == 1) { editor_.decline_style_save(session); continue; }
            if (choice != 0 || !save_styles_as(session)) return false;
            continue;
        }
        const int choice = ui::ask(redraw(), "Style Sheet", {"Save changes to " + file_name(session->path) + "?", kOthersChange},
                                   {"&Update", "&Save as new", "&Don't save", "Cancel"});
        if (choice == 2) { editor_.decline_style_save(session); continue; }
        if (choice == 1) { if (!save_styles_as(session)) return false; continue; }
        if (choice != 0) return false;
        try { editor_.save_style_sheet(session); }
        catch (const std::exception& error) {
            ui::ask(redraw(), "Save Style Sheet", message_lines(error.what()), {"OK"}); return false;
        }
    }
    return true;
}
} // namespace ep
